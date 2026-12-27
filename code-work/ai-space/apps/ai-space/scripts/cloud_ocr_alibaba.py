#!/usr/bin/env python3
"""Optional Alibaba Cloud Vision OCR accelerator writing directly to AI Space ocr-cache.

Strictly OCR-only: extracts text/tables from failed or pending images and scanned PDF pages,
writes results into the local ocr-cache for zero-cost reuse, enforces hard page/token limits,
and logs per-run plus cumulative token usage. Never generates summaries or keywords.
"""
import argparse
import base64
from concurrent.futures import FIRST_COMPLETED, ThreadPoolExecutor, wait
import contextlib
import datetime as dt
import hashlib
import io
import json
import os
from pathlib import Path
import re
import shutil
import signal
import sqlite3
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.parse
import urllib.request
import uuid

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ocr_cache
import native_worker
from ocr_budget import run_pdf_tool
from smart_space_extract import EXTRACTOR_VERSION, IMAGE_SUFFIXES, OCR_CACHE_LIMIT_BYTES

DEFAULT_BASE_URL = "https://dashscope.aliyuncs.com/compatible-mode/v1"
DEFAULT_MODEL = "qwen-vl-ocr"
DEFAULT_CONFIG_PATH = Path.home() / ".config/ai-space/alibaba-ocr.json"
DEFAULT_DB_PATH = Path.home() / ".local/share/ai-space/knowledge/smart-space-knowledge.sqlite"
OCR_PROMPT = "仅准确提取图片中的所有文字与表格内容，保持原文结构，不要添加任何解释或总结。"
PAGE_NEEDS_OCR_RE = re.compile(r"page_needs_ocr:(\d+)")


def default_config_path() -> Path:
    return Path(
        os.environ.get("AI_SPACE_ALIBABA_OCR_CONFIG", str(DEFAULT_CONFIG_PATH))
    ).expanduser()


def normalize_openai_base_url(url: str) -> str:
    cleaned = str(url or "").strip().rstrip("/")
    if not cleaned:
        return ""
    for suffix in ("/chat/completions", "/models"):
        if cleaned.endswith(suffix):
            cleaned = cleaned[: -len(suffix)].rstrip("/")
    if cleaned.endswith("/apps/anthropic") or cleaned.endswith("/apps/anthropic/v1"):
        root = cleaned.split("/apps/anthropic", 1)[0].rstrip("/")
        if "aliyuncs.com" in root or "dashscope" in root:
            return root + "/compatible-mode/v1"
    return cleaned


def mask_secret(secret: str) -> str:
    value = str(secret or "").strip()
    if len(value) <= 10:
        return "***" if value else ""
    return f"{value[:6]}...{value[-4:]}"


def load_settings(args, stdin_cfg=None) -> dict:
    config_path = Path(args.config).expanduser() if args.config else default_config_path()
    file_cfg = {}
    if config_path.is_file() and not config_path.is_symlink():
        try:
            loaded = json.loads(config_path.read_text(encoding="utf-8"))
            if isinstance(loaded, dict):
                file_cfg = loaded
        except (OSError, ValueError, UnicodeError):
            file_cfg = {}
    stdin_cfg = (
        {k: v for k, v in stdin_cfg.items() if v is not None}
        if isinstance(stdin_cfg, dict)
        else {}
    )
    env_key = os.environ.get("DASHSCOPE_API_KEY", "").strip()
    # Select credentials and their endpoint as a pair. A DashScope key without
    # an env URL belongs to the official endpoint, not the last UI selection.
    if {"api_key", "base_url"} & stdin_cfg.keys():
        api_key, base_url = stdin_cfg.get("api_key"), stdin_cfg.get("base_url")
    elif env_key:
        api_key, base_url = env_key, os.environ.get("DASHSCOPE_BASE_URL", "")
    else:
        api_key, base_url = file_cfg.get("api_key"), file_cfg.get("base_url")
    api_key = str(api_key or "").strip()
    base_url = normalize_openai_base_url(base_url) or DEFAULT_BASE_URL
    explicit_url = normalize_openai_base_url(args.base_url)
    explicit_key = (args.api_key or "").strip()
    if explicit_key:
        api_key, base_url = explicit_key, explicit_url or DEFAULT_BASE_URL
    elif explicit_url and explicit_url != base_url:
        # A URL-only override must not forward credentials from a different route.
        api_key, base_url = "", explicit_url
    file_cfg = {**file_cfg, **stdin_cfg}
    model = (
        args.model
        or os.environ.get("AI_SPACE_ALIBABA_OCR_MODEL", "")
        or str(file_cfg.get("model", "") or "")
        or DEFAULT_MODEL
    ).strip()

    def pick_str(cli_val, key, default):
        if cli_val is not None:
            return str(cli_val)
        val = file_cfg.get(key)
        return default if val is None else str(val)

    def pick_int(cli_val, key, default):
        if cli_val is not None:
            return int(cli_val)
        val = file_cfg.get(key)
        return default if val is None else int(val)

    mode = pick_str(args.mode, "mode", "pending-pdfs").strip() or "pending-pdfs"
    if mode not in {"failed", "pending-pdfs", "pending-images", "all-pending"}:
        mode = "pending-pdfs"
    return {
        "api_key": api_key,
        "base_url": base_url,
        "model": model,
        "config_path": config_path,
        "enabled": bool(file_cfg.get("enabled", False)),
        "mode": mode,
        "scope": pick_str(args.scope, "scope", "").strip(),
        "min_bytes": max(0, pick_int(args.min_bytes, "min_bytes", 30720)),
        "max_pages": max(0, pick_int(args.max_pages, "max_pages", 50)),
        "max_tokens": max(0, pick_int(args.max_tokens, "max_tokens", 200000)),
        "workers": max(1, min(8, pick_int(args.workers, "workers", 4))),
        "max_dim": max(256, pick_int(args.max_dim, "max_dim", 1600)),
        "cache_only_local": bool(file_cfg.get("cache_only_local", True)),
        "disable_thinking": bool(file_cfg.get("disable_thinking", True)),
    }


def source_revision_for(path: Path):
    info = path.stat()
    return (info.st_dev, info.st_ino, info.st_size, info.st_mtime_ns, info.st_ctime_ns)


def cache_path_for(path: Path, page, cache_dir: Path, ocr_languages: str) -> Path:
    rev = source_revision_for(path)
    key = native_worker.digest(
        "|".join((str(path.resolve()), str(rev), str(page), EXTRACTOR_VERSION, ocr_languages))
    )
    return cache_dir / (key + ".txt")


def file_content_sha256(path: Path, memo: dict = None) -> str:
    st = path.stat()
    memo_key = (st.st_dev, st.st_ino, st.st_size, st.st_mtime_ns, st.st_ctime_ns)
    if memo is not None and memo_key in memo:
        return memo[memo_key]
    hexdig = native_worker.request("hash_file", str(path.absolute()), timeout=120)
    if not isinstance(hexdig, str) or not re.fullmatch("[a-f0-9]{64}", hexdig):
        from text_safety import open_regular_binary

        digest = hashlib.sha256()
        with open_regular_binary(path) as handle:
            for chunk in iter(lambda: handle.read(1024 * 1024), b""):
                digest.update(chunk)
        hexdig = digest.hexdigest()
    if source_revision_for(path) != memo_key:
        raise OSError("source changed during hashing")
    if memo is not None:
        memo[memo_key] = hexdig
    return hexdig


def content_cache_key_for(content_hash: str, page, ocr_languages: str) -> str:
    return native_worker.digest(f"{content_hash}|{page}|{EXTRACTOR_VERSION}|{ocr_languages}")


def content_cache_path_for(content_hash: str, page, cache_dir: Path, ocr_languages: str) -> Path:
    return (
        cache_dir
        / "by-content"
        / (content_cache_key_for(content_hash, page, ocr_languages) + ".txt")
    )


def encode_image_jpeg_data_url(image_path: Path, max_dim: int) -> str:
    from PIL import Image, ImageOps

    with Image.open(image_path) as img:
        img = ImageOps.exif_transpose(img)
        if img.mode != "RGB":
            if img.mode in ("RGBA", "LA") or (img.mode == "P" and "transparency" in img.info):
                background = Image.new("RGB", img.size, (255, 255, 255))
                converted = img.convert("RGBA")
                background.paste(converted, mask=converted.split()[-1])
                img = background
            else:
                img = img.convert("RGB")
        if max_dim > 0 and max(img.size) > max_dim:
            img.thumbnail((max_dim, max_dim), Image.Resampling.LANCZOS)
        buf = io.BytesIO()
        img.save(buf, format="JPEG", quality=85, optimize=True)
    b64 = base64.b64encode(buf.getvalue()).decode("ascii")
    return "data:image/jpeg;base64," + b64


def render_pdf_page_png(pdf_path: Path, page_no: int, tmp_dir: Path) -> Path:
    pdftoppm = shutil.which("pdftoppm")
    if not pdftoppm:
        raise RuntimeError("pdftoppm 未安装，无法渲染 PDF 页面")
    prefix = tmp_dir / f"page-{page_no}"
    image = Path(str(prefix) + ".png")
    res = run_pdf_tool(
        [
            pdftoppm,
            "-f",
            str(page_no),
            "-l",
            str(page_no),
            "-singlefile",
            "-r",
            "150",
            "-png",
            str(pdf_path),
            str(prefix),
        ],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.PIPE,
        timeout=120,
        check=False,
    )
    if res.returncode != 0 or not image.is_file():
        detail = res.stderr[:200].decode("utf-8", errors="replace").strip()
        raise RuntimeError(f"渲染 PDF 第 {page_no} 页失败: {detail or res.returncode}")
    return image


def pdf_empty_text_pages(pdf_path: Path) -> list:
    pdftotext = shutil.which("pdftotext")
    if not pdftotext:
        return []
    with tempfile.TemporaryDirectory(prefix="cloud-ocr-txt-") as tmp:
        out = Path(tmp) / "text.txt"
        res = run_pdf_tool(
            [pdftotext, "-layout", "-enc", "UTF-8", str(pdf_path), str(out)],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.PIPE,
            timeout=120,
            check=False,
        )
        if res.returncode != 0 or not out.is_file():
            return []
        if native_worker.enabled():
            empty = []
            try:
                for record in native_worker.records(dict(kind="pdf-layer", path=str(out))):
                    if record == ["done"]:
                        return empty
                    if record[0] != "page":
                        break
                    if not record[2].strip():
                        empty.append(record[1])
            except (OSError, ValueError, subprocess.SubprocessError):
                pass
        content = out.read_text(encoding="utf-8", errors="replace")
        pages = content.split("\f")
        if pages and not pages[-1].strip():
            # pdftotext usually appends a trailing form-feed after the last page.
            pages = pages[:-1]
        return [idx for idx, text in enumerate(pages, 1) if not text.strip()]


def _should_pass_disable_thinking(model_name: str, disable_thinking: bool) -> bool:
    if not disable_thinking:
        return False
    lower = (model_name or "").strip().lower()
    if lower.startswith(("qwen-vl-ocr", "glm-", "kimi-k2.5", "kimi-k2.6")):
        return False
    return True


class _NoRedirectHandler(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        raise urllib.error.HTTPError(req.full_url, code, f"Refusing redirect to {newurl}", headers, fp)


def _validate_remote_url(url: str) -> str:
    parsed = urllib.parse.urlparse(str(url or "").strip())
    scheme = (parsed.scheme or "").lower()
    host = (parsed.hostname or "").lower()
    if not host:
        raise ValueError("接口地址缺少主机名")
    if parsed.username or parsed.password:
        raise ValueError("接口地址不允许内嵌凭据")
    if scheme == "https":
        return str(url).strip()
    if scheme == "http" and host in ("127.0.0.1", "localhost", "::1"):
        return str(url).strip()
    raise ValueError("接口地址必须使用 https://（仅本机回环地址允许 http://）")


def _urlopen_no_redirect(req: urllib.request.Request, timeout: int):
    opener = urllib.request.build_opener(_NoRedirectHandler())
    return opener.open(req, timeout=timeout)


def _escape_sql_like(prefix: str) -> str:
    return prefix.replace("\\", "\\\\").replace("%", "\\%").replace("_", "\\_")


def call_vision_ocr(data_url: str, settings: dict, timeout: int = 90) -> tuple:
    endpoint = _validate_remote_url(settings["base_url"]) + "/chat/completions"

    def post_once(include_disable_thinking: bool) -> dict:
        body = {
            "model": settings["model"],
            "messages": [
                {
                    "role": "user",
                    "content": [
                        {"type": "image_url", "image_url": {"url": data_url}},
                        {"type": "text", "text": OCR_PROMPT},
                    ],
                }
            ],
            "temperature": 0,
        }
        if include_disable_thinking:
            body["enable_thinking"] = False
        payload = json.dumps(body, ensure_ascii=False).encode("utf-8")
        req = urllib.request.Request(
            endpoint,
            data=payload,
            headers={
                "Content-Type": "application/json",
                "Authorization": "Bearer " + settings["api_key"],
            },
            method="POST",
        )
        with _urlopen_no_redirect(req, timeout=timeout) as resp:
            raw = resp.read(4 * 1024 * 1024)
        return json.loads(raw.decode("utf-8"))

    use_disable_thinking = _should_pass_disable_thinking(
        settings.get("model", ""), bool(settings.get("disable_thinking", True))
    )
    data = None
    max_attempts = 3
    for attempt in range(max_attempts):
        try:
            data = post_once(use_disable_thinking)
            break
        except urllib.error.HTTPError as err:
            detail = ""
            with contextlib.suppress(Exception):
                detail = err.read(512).decode("utf-8", errors="replace")
            if (
                use_disable_thinking
                and err.code == 400
                and ("enable_thinking" in detail or "invalid_parameter" in detail)
            ):
                use_disable_thinking = False
                continue
            if err.code in (429, 500, 502, 503, 504) and attempt + 1 < max_attempts:
                time.sleep(1.5 * (attempt + 1))
                continue
            raise RuntimeError(f"HTTP {err.code}: {detail[:200]}") from err
        except urllib.error.URLError as err:
            if attempt + 1 < max_attempts:
                time.sleep(1.5 * (attempt + 1))
                continue
            raise RuntimeError(f"网络请求失败: {err.reason}") from err
    if data is None:
        raise RuntimeError("API 未返回有效响应")
    parsed = native_worker.request("cloud", dict(op="response", data=data))
    if isinstance(parsed, list) and len(parsed) == 4:
        return tuple(parsed)
    choices = data.get("choices") or []
    if not choices:
        raise RuntimeError("API 响应缺少 choices")
    message = choices[0].get("message") or {}
    content = message.get("content", "")
    if isinstance(content, list):
        parts = []
        for block in content:
            if isinstance(block, dict) and block.get("type") == "text":
                parts.append(str(block.get("text", "")))
        text = "\n".join(parts)
    else:
        text = str(content or "")
    usage = data.get("usage") or {}
    prompt_tokens = int(usage.get("prompt_tokens", 0) or 0)
    completion_tokens = int(usage.get("completion_tokens", 0) or 0)
    total_tokens = int(usage.get("total_tokens", prompt_tokens + completion_tokens) or 0)
    return text.strip(), prompt_tokens, completion_tokens, total_tokens


def query_candidates(db_path: Path, mode: str, scope: str) -> list:
    if not db_path.is_file():
        raise FileNotFoundError(f"知识库不存在: {db_path}")
    image_exts = sorted(ext.lstrip(".") for ext in IMAGE_SUFFIXES)
    image_placeholders = ",".join("?" for _ in image_exts)
    all_media_exts = image_exts + ["pdf"]
    media_placeholders = ",".join("?" for _ in all_media_exts)

    where_clauses = ["i.document_id IS NULL"]
    params = []
    if mode == "failed":
        where_clauses.append(
            f"e.status IN ('failed','missing') AND lower(d.suffix) IN ({media_placeholders})"
        )
        params.extend(all_media_exts)
    elif mode == "pending-pdfs":
        where_clauses.append(
            "lower(d.suffix) = 'pdf' AND ((e.status = 'partial' AND e.issues_json LIKE '%page_needs_ocr%') OR e.status = 'failed')"
        )
    elif mode == "pending-images":
        where_clauses.append(
            f"lower(d.suffix) IN ({image_placeholders}) AND ((e.status = 'partial' AND e.issues_json LIKE '%image_needs_ocr%') OR e.status = 'failed')"
        )
        params.extend(image_exts)
    elif mode == "all-pending":
        where_clauses.append(
            f"((lower(d.suffix) = 'pdf' AND ((e.status = 'partial' AND e.issues_json LIKE '%page_needs_ocr%') OR e.status = 'failed')) "
            f"OR (lower(d.suffix) IN ({image_placeholders}) AND ((e.status = 'partial' AND e.issues_json LIKE '%image_needs_ocr%') OR e.status = 'failed')))"
        )
        params.extend(image_exts)
    else:
        raise ValueError(f"不支持的模式: {mode}")

    scope_prefix = ""
    if scope:
        norm_scope = os.path.realpath(os.path.abspath(os.path.expanduser(scope)))
        scope_prefix = norm_scope.rstrip(os.sep) + os.sep
        where_clauses.append("(d.path = ? OR d.path LIKE ? ESCAPE '\\')")
        params.extend([norm_scope, _escape_sql_like(scope_prefix) + "%"])

    with contextlib.closing(
        sqlite3.connect(db_path.as_uri() + "?mode=ro", uri=True, timeout=5)
    ) as db:
        db.execute("PRAGMA query_only=ON")
        has_availability = bool(
            db.execute("SELECT 1 FROM sqlite_master WHERE name='document_availability'").fetchone()
        )
        avail_join = (
            "LEFT JOIN document_availability a ON a.document_id = d.id " if has_availability else ""
        )
        if has_availability:
            where_clauses.append("COALESCE(a.status, 'present') != 'unseen'")
        sql = (
            "SELECT d.id, d.path, lower(d.suffix), d.size, e.status, e.issues_json "
            "FROM documents d "
            "JOIN extraction_state e ON e.document_id = d.id "
            "LEFT JOIN ignored_documents i ON i.document_id = d.id "
            f"{avail_join}"
            f"WHERE {' AND '.join(where_clauses)} "
            "ORDER BY d.size ASC, d.path ASC"
        )
        return db.execute(sql, params).fetchall()


def load_usage_history(usage_log: Path) -> list:
    if not usage_log.is_file():
        return []
    entries = []
    for line in usage_log.read_text(encoding="utf-8", errors="replace").splitlines():
        line = line.strip()
        if not line:
            continue
        with contextlib.suppress(ValueError):
            obj = json.loads(line)
            if isinstance(obj, dict):
                entries.append(obj)
    return entries


def append_usage_record(usage_log: Path, record: dict) -> dict:
    history = load_usage_history(usage_log)
    prev_total = sum(int(item.get("total_tokens", 0) or 0) for item in history)
    record["cumulative_total_tokens"] = prev_total + int(record.get("total_tokens", 0) or 0)
    usage_log.parent.mkdir(parents=True, exist_ok=True)
    with usage_log.open("a", encoding="utf-8") as handle:
        handle.write(json.dumps(record, ensure_ascii=False, separators=(",", ":")) + "\n")
    with contextlib.suppress(OSError):
        os.chmod(str(usage_log), 0o600)
    return record


def query_same_size_paths(db_path: Path, size: int) -> list:
    if db_path is None or not db_path.is_file():
        return []
    with contextlib.closing(
        sqlite3.connect(db_path.as_uri() + "?mode=ro", uri=True, timeout=5)
    ) as db:
        db.execute("PRAGMA query_only=ON")
        return [
            row[0]
            for row in db.execute(
                "SELECT path FROM documents WHERE size = ? ORDER BY id ASC", (int(size),)
            ).fetchall()
        ]


def print_stats(usage_log: Path) -> int:
    history = load_usage_history(usage_log)
    total_prompt = sum(int(r.get("prompt_tokens", 0) or 0) for r in history)
    total_completion = sum(int(r.get("completion_tokens", 0) or 0) for r in history)
    total_tokens = sum(int(r.get("total_tokens", 0) or 0) for r in history)
    total_pages = sum(int(r.get("pages_processed", 0) or 0) for r in history)
    total_dedup = sum(int(r.get("dedup_hits", 0) or 0) for r in history)
    avg = round(total_tokens / total_pages, 1) if total_pages else 0.0
    print(f"=== 阿里视觉 OCR Token 消耗统计 ({usage_log}) ===")
    print(
        f"历史运行次数: {len(history)} | 累计处理页数: {total_pages} | 去重免调页数: {total_dedup} | "
        f"累计 Token: {total_tokens} (输入 {total_prompt} + 输出 {total_completion}) | "
        f"平均每页: {avg} tokens"
    )
    if history:
        print("最近 10 次记录:")
        for r in history[-10:]:
            print(
                f"  - {r.get('finished_at', '')} | 模式={r.get('mode')} | 页数={r.get('pages_processed', 0)} | "
                f"缓存命中={r.get('cache_hits', 0)} | 去重复用={r.get('dedup_hits', 0)} | 本次Token={r.get('total_tokens', 0)} "
                f"(输入 {r.get('prompt_tokens', 0)} / 输出 {r.get('completion_tokens', 0)}) | 累计={r.get('cumulative_total_tokens', 0)}"
            )
    return 0


def build_page_tasks(
    rows: list,
    cache_dir: Path,
    ocr_languages: str,
    min_bytes: int,
    max_pages: int,
    db_path: Path = None,
) -> tuple:
    tasks = []
    reused_actions = []
    pending_by_content = {}
    hash_memo = {}
    siblings_by_size = {}
    files_considered = 0
    cache_hits = 0
    dedup_hits = 0
    skipped_small = 0
    skipped_nonregular = 0

    def add_or_dedup_page(path: Path, st_size: int, kind: str, page, target: Path) -> bool:
        nonlocal cache_hits, dedup_hits
        if target.is_file() and not target.is_symlink():
            cache_hits += 1
            return True
        try:
            content_hash = file_content_sha256(path, hash_memo)
        except OSError:
            return True
        dedup_key = content_cache_key_for(content_hash, page, ocr_languages)
        dedup_path = cache_dir / "by-content" / (dedup_key + ".txt")
        if dedup_path.is_file() and not dedup_path.is_symlink():
            reused_actions.append((dedup_path, target, dedup_path))
            dedup_hits += 1
            return True
        if db_path is not None and db_path.is_file():
            sibling_paths = siblings_by_size.get(st_size)
            if sibling_paths is None:
                sibling_paths = query_same_size_paths(db_path, st_size)
                siblings_by_size[st_size] = sibling_paths
            for sib_str in sibling_paths:
                if sib_str == str(path):
                    continue
                sib = Path(sib_str)
                if sib.is_symlink() or not sib.is_file():
                    continue
                try:
                    sib_st = sib.stat()
                    if sib_st.st_size != st_size:
                        continue
                    sib_cache = cache_path_for(sib, page, cache_dir, ocr_languages)
                    if not sib_cache.is_file() or sib_cache.is_symlink():
                        continue
                    if file_content_sha256(sib, hash_memo) == content_hash:
                        reused_actions.append((sib_cache, target, dedup_path))
                        dedup_hits += 1
                        return True
                except OSError:
                    continue
        if dedup_key in pending_by_content:
            primary = pending_by_content[dedup_key]
            if target != primary["cache_path"] and target not in primary["duplicate_targets"]:
                primary["duplicate_targets"].append(target)
            dedup_hits += 1
            return True
        if max_pages > 0 and len(tasks) >= max_pages:
            return False
        task = {
            "path": path,
            "kind": kind,
            "page": page,
            "cache_path": target,
            "revision": source_revision_for(path),
            "dedup_path": dedup_path,
            "duplicate_targets": [],
        }
        tasks.append(task)
        pending_by_content[dedup_key] = task
        return True

    limit_reached = False
    for _doc_id, path_str, suffix, _db_size, _status, issues_json in rows:
        path = Path(path_str)
        if path.is_symlink() or not path.is_file():
            skipped_nonregular += 1
            continue
        try:
            st = path.stat()
        except OSError:
            skipped_nonregular += 1
            continue
        issues = []
        with contextlib.suppress(ValueError):
            parsed = json.loads(issues_json or "[]")
            if isinstance(parsed, list):
                issues = [str(x) for x in parsed]
        candidate = native_worker.request("cloud", dict(op="candidate", issues=issues))
        skip = (
            candidate.get("skip")
            if isinstance(candidate, dict)
            else any(
                (msg.startswith("pdftotext failed") and "Incorrect password" in msg)
                or msg.startswith(("non_regular_source:", "unsupported container:"))
                for msg in issues
            )
        )
        if skip:
            skipped_nonregular += 1
            continue
        if suffix != "pdf" and st.st_size < min_bytes:
            skipped_small += 1
            continue
        file_handled = False
        if suffix != "pdf":
            target = cache_path_for(path, "image", cache_dir, ocr_languages)
            if add_or_dedup_page(path, st.st_size, "image", "image", target):
                file_handled = True
            else:
                limit_reached = True
        else:
            pages = (
                candidate["pages"]
                if isinstance(candidate, dict)
                else [
                    int(m.group(1)) for msg in issues for m in [PAGE_NEEDS_OCR_RE.match(msg)] if m
                ]
            )
            if not pages:
                pages = pdf_empty_text_pages(path)
            if not pages:
                file_handled = True
            for page_no in pages:
                target = cache_path_for(path, page_no, cache_dir, ocr_languages)
                if add_or_dedup_page(path, st.st_size, "pdf", page_no, target):
                    file_handled = True
                else:
                    limit_reached = True
                    break
        if file_handled:
            files_considered += 1
        if limit_reached:
            break

    return (
        tasks,
        {
            "files_considered": files_considered,
            "cache_hits": cache_hits,
            "dedup_hits": dedup_hits,
            "reused_actions": reused_actions,
            "skipped_small": skipped_small,
            "skipped_nonregular": skipped_nonregular,
        },
    )


def _preferred_ocr_rank(model_id: str) -> tuple:
    lower = model_id.lower()
    priority = [
        "deepseek-v4.1-flash",
        "deepseek-v4.1-flash-1214",
        "deepseek-v4.1-flash-1017",
        "qwen3.8-flash",
        "qwen3.6-flash",
        "qwen3.6-plus",
        "qwen3.7-plus",
        "kimi-k2.6",
        "kimi-k2.5",
        "qwen-vl-ocr",
        "qwen-vl-ocr-latest",
        "qwen-vl-plus",
    ]
    if lower in priority:
        return (0, priority.index(lower), lower)
    if any(tag in lower for tag in ("vl", "ocr", "v4.1", "flash", "qwen3", "qwen4", "kimi")):
        return (1, 0, lower)
    return (2, 0, lower)


def discover_ai_station_profiles(home: Path = None) -> list:
    base_home = home or Path.home()
    profiles = []
    seen = {}

    def add_profile(
        source: str,
        label: str,
        base_url: str,
        api_key: str,
        models: list,
        default_model: str = "",
        active: bool = False,
        note: str = "",
    ) -> None:
        norm_url = normalize_openai_base_url(base_url)
        key = str(api_key or "").strip()
        if not norm_url or not key:
            return
        dedupe_key = (norm_url, key)
        cleaned_models = []
        for item in models:
            m = str(item or "").strip()
            if m and m not in cleaned_models:
                cleaned_models.append(m)
        if default_model and default_model not in cleaned_models:
            cleaned_models.insert(0, default_model)
        if dedupe_key in seen:
            existing = seen[dedupe_key]
            for m in cleaned_models:
                if m not in existing["models"]:
                    existing["models"].append(m)
            if active and not existing["active"]:
                existing["active"] = True
                existing["label"] = label
            if not existing["default_model"] and default_model:
                existing["default_model"] = default_model
            return
        entry = {
            "source": source,
            "label": label,
            "base_url": norm_url,
            "api_key": key,
            "api_key_masked": mask_secret(key),
            "models": cleaned_models,
            "default_model": default_model or (cleaned_models[0] if cleaned_models else ""),
            "active": active,
            "note": note,
        }
        seen[dedupe_key] = entry
        profiles.append(entry)

    # 1. Inspect AI小站 (liquid-cli) active backend & model selection
    station_backend = ""
    station_dsh_provider = ""
    station_dsh_model = ""
    station_settings_path = base_home / ".config/liquid-cli/settings.json"
    if station_settings_path.is_file() and not station_settings_path.is_symlink():
        with contextlib.suppress(OSError, ValueError, UnicodeError):
            st_obj = json.loads(station_settings_path.read_text(encoding="utf-8"))
            if isinstance(st_obj, dict):
                station_backend = str(st_obj.get("backend", "") or "")
                dsh_prof = (st_obj.get("backendProfiles") or {}).get("deepseek") or {}
                raw_dsh_model = str(dsh_prof.get("model", "") or "")
                if raw_dsh_model.startswith("["):
                    with contextlib.suppress(ValueError):
                        arr = json.loads(raw_dsh_model)
                        if isinstance(arr, list) and len(arr) >= 2:
                            station_dsh_provider = str(arr[0] or "")
                            station_dsh_model = str(arr[1] or "")

    # 2. Inspect CC Switch providers DB (shared with AI小站 / DeepSeek Harness / Claude / Codex)
    cc_db = base_home / ".cc-switch/cc-switch.db"
    if cc_db.is_file() and not cc_db.is_symlink():
        with contextlib.suppress(sqlite3.Error, ValueError):
            with contextlib.closing(
                sqlite3.connect(cc_db.as_uri() + "?mode=ro", uri=True, timeout=2)
            ) as conn:
                rows = conn.execute(
                    "SELECT app_type, id, name, settings_config, is_current FROM providers ORDER BY sort_index ASC, name ASC"
                ).fetchall()
            for app_type, prov_id, name, sc_raw, is_current in rows:
                if not sc_raw:
                    continue
                with contextlib.suppress(ValueError):
                    sc = json.loads(sc_raw)
                    if not isinstance(sc, dict):
                        continue
                    opts = sc.get("options") if isinstance(sc.get("options"), dict) else {}
                    env = sc.get("env") if isinstance(sc.get("env"), dict) else {}
                    models_dict = sc.get("models") if isinstance(sc.get("models"), dict) else {}
                    model_list = [str(k) for k in models_dict.keys()]
                    catalog = (
                        sc.get("modelCatalog", {}).get("models", [])
                        if isinstance(sc.get("modelCatalog"), dict)
                        else []
                    )
                    for item in catalog:
                        if isinstance(item, dict) and item.get("model"):
                            model_list.append(str(item["model"]))

                    if app_type == "dsh":
                        base_url = str(opts.get("baseURL") or sc.get("baseURL") or "")
                        api_key = str(opts.get("apiKey") or "")
                        if not api_key and prov_id == "aliyun-token-plan":
                            api_key = _read_dsh_credential(base_home, "ALIYUN_TOKEN_PLAN_API_KEY")
                        active_here = (
                            station_backend == "deepseek" and station_dsh_provider == prov_id
                        ) or bool(is_current)
                        def_model = (
                            station_dsh_model
                            if (station_dsh_provider == prov_id and station_dsh_model)
                            else (
                                "deepseek-v4.1-flash" if "deepseek-v4.1-flash" in model_list else ""
                            )
                        )
                        add_profile(
                            "cc-switch-dsh",
                            f"AI小站 / CC Switch · {name or prov_id}",
                            base_url,
                            api_key,
                            model_list,
                            default_model=def_model,
                            active=active_here,
                            note="DeepSeek Harness 渠道（已配置 OpenAI 兼容接口）",
                        )
                    elif app_type == "claude":
                        raw_url = str(env.get("ANTHROPIC_BASE_URL") or "")
                        api_key = str(
                            env.get("ANTHROPIC_AUTH_TOKEN") or env.get("ANTHROPIC_API_KEY") or ""
                        )
                        norm_url = normalize_openai_base_url(raw_url)
                        if not norm_url or (
                            "/apps/anthropic" not in raw_url and "compatible-mode" not in norm_url
                        ):
                            continue
                        def_model = str(sc.get("model") or env.get("ANTHROPIC_MODEL") or "")
                        if def_model:
                            model_list.insert(0, def_model)
                        active_here = bool(is_current) and station_backend == "claude"
                        add_profile(
                            "cc-switch-claude",
                            f"AI小站 / CC Switch · {name or prov_id}",
                            norm_url,
                            api_key,
                            model_list,
                            default_model=def_model,
                            active=active_here,
                            note="已自动从 Anthropic 入口转换为 OpenAI 兼容视觉接口",
                        )

    # 3. Inspect AI小站 DeepSeek Harness credentials YAML
    dsh_key = _read_dsh_credential(base_home, "ALIYUN_TOKEN_PLAN_API_KEY")
    if dsh_key:
        add_profile(
            "ai-station-dsh",
            "AI小站 · DeepSeek Harness (阿里云 Token Plan)",
            "https://token-plan.cn-beijing.maas.aliyuncs.com/compatible-mode/v1",
            dsh_key,
            [
                m
                for m in [station_dsh_model, "deepseek-v4.1-flash", "deepseek-v4.1-flash-1214"]
                if m
            ],
            default_model=station_dsh_model or "deepseek-v4.1-flash",
            active=(station_backend == "deepseek"),
            note="来自 AI小站 (~/.dsh/.credentials.yaml)",
        )

    # 4. Inspect AI小站 Claude settings files (~/.claude/settings.json, ~/.claude-t3-bailian/settings.json)
    for tag, rel in (
        ("AI小站 · Claude 主配置", ".claude/settings.json"),
        ("Claude T3 百炼配置", ".claude-t3-bailian/settings.json"),
    ):
        cfg_file = base_home / rel
        if not cfg_file.is_file() or cfg_file.is_symlink():
            continue
        with contextlib.suppress(OSError, ValueError, UnicodeError):
            obj = json.loads(cfg_file.read_text(encoding="utf-8"))
            env = obj.get("env") if isinstance(obj.get("env"), dict) else {}
            raw_url = str(env.get("ANTHROPIC_BASE_URL") or "")
            api_key = str(env.get("ANTHROPIC_AUTH_TOKEN") or env.get("ANTHROPIC_API_KEY") or "")
            if "maas.aliyuncs.com" in raw_url or "dashscope.aliyuncs.com" in raw_url:
                def_model = str(obj.get("model") or env.get("ANTHROPIC_MODEL") or "")
                add_profile(
                    "claude-settings",
                    tag,
                    normalize_openai_base_url(raw_url),
                    api_key,
                    [m for m in [def_model, "deepseek-v4.1-flash"] if m],
                    default_model=def_model or "deepseek-v4.1-flash",
                    active=(station_backend == "claude" and rel == ".claude/settings.json"),
                    note=f"来自 ~/{rel}",
                )

    profiles.sort(
        key=lambda item: (
            0 if "token-plan" in item["base_url"] else 1,
            0 if item["active"] else 1,
            item["label"],
        )
    )
    return profiles


def _read_dsh_credential(home: Path, ref_name: str) -> str:
    cred_path = home / ".dsh/.credentials.yaml"
    if not cred_path.is_file() or cred_path.is_symlink():
        return ""
    with contextlib.suppress(OSError, UnicodeError):
        pattern = re.compile(rf"^\s*{re.escape(ref_name)}\s*:\s*(.+?)\s*$", re.MULTILINE)
        match = pattern.search(cred_path.read_text(encoding="utf-8", errors="replace"))
        if match:
            return match.group(1).strip().strip("'\"")
    return ""


def fetch_remote_models(base_url: str, api_key: str, timeout: int = 20) -> list:
    norm_url = _validate_remote_url(normalize_openai_base_url(base_url))
    if not norm_url or not api_key:
        raise ValueError("接口地址和 API Key 不能为空")
    req = urllib.request.Request(
        norm_url + "/models", headers={"Authorization": "Bearer " + api_key}, method="GET"
    )
    try:
        with _urlopen_no_redirect(req, timeout=timeout) as resp:
            data = json.loads(resp.read(2 * 1024 * 1024).decode("utf-8"))
    except urllib.error.HTTPError as err:
        detail = ""
        with contextlib.suppress(Exception):
            detail = err.read(512).decode("utf-8", errors="replace")
        raise RuntimeError(f"HTTP {err.code}: {detail[:200]}") from err
    rows = data.get("data") if isinstance(data, dict) else None
    if not isinstance(rows, list):
        raise RuntimeError("接口未返回标准 models 列表")
    ids = []
    for row in rows:
        if isinstance(row, dict) and row.get("id"):
            mid = str(row["id"]).strip()
            if mid and mid not in ids:
                ids.append(mid)
    ids.sort(key=_preferred_ocr_rank)
    return ids


def test_vision_ocr_sample(settings: dict) -> dict:
    from PIL import Image, ImageDraw

    img = Image.new("RGB", (200, 60), "white")
    ImageDraw.Draw(img).text((16, 18), "OCR TEST 2026", fill="black")
    buf = io.BytesIO()
    img.save(buf, format="JPEG", quality=85)
    data_url = "data:image/jpeg;base64," + base64.b64encode(buf.getvalue()).decode("ascii")
    text, p_tok, c_tok, t_tok = call_vision_ocr(data_url, settings, timeout=30)
    return {
        "ok": True,
        "model": settings["model"],
        "text": text,
        "prompt_tokens": p_tok,
        "completion_tokens": c_tok,
        "total_tokens": t_tok,
    }


def run_ocr_accelerator(args) -> int:
    stdin_cfg = None
    if getattr(args, "stdin_config", False):
        raw_stdin = sys.stdin.read().strip()
        if raw_stdin:
            with contextlib.suppress(ValueError):
                parsed = json.loads(raw_stdin)
                if isinstance(parsed, dict):
                    stdin_cfg = parsed

    if getattr(args, "discover_profiles", False):
        profiles = discover_ai_station_profiles()
        print(json.dumps({"ok": True, "profiles": profiles}, ensure_ascii=False))
        return 0

    if getattr(args, "list_models", False):
        settings = load_settings(args, stdin_cfg=stdin_cfg)
        try:
            models = fetch_remote_models(settings["base_url"], settings["api_key"])
            print(
                json.dumps(
                    {"ok": True, "base_url": settings["base_url"], "models": models},
                    ensure_ascii=False,
                )
            )
            return 0
        except Exception as exc:
            print(json.dumps({"ok": False, "error": str(exc)}, ensure_ascii=False))
            return 1

    if getattr(args, "test_vision", False):
        settings = load_settings(args, stdin_cfg=stdin_cfg)
        try:
            res = test_vision_ocr_sample(settings)
            print(json.dumps(res, ensure_ascii=False))
            return 0
        except Exception as exc:
            print(
                json.dumps(
                    {"ok": False, "model": settings["model"], "error": str(exc)}, ensure_ascii=False
                )
            )
            return 1

    db_path = Path(args.db).expanduser()
    cache_dir = (
        Path(args.cache_dir).expanduser() if args.cache_dir else db_path.parent / "ocr-cache"
    )
    usage_log = (
        Path(args.usage_log).expanduser()
        if args.usage_log
        else db_path.parent / "cloud-ocr-usage.jsonl"
    )
    if args.stats:
        return print_stats(usage_log)

    settings = load_settings(args, stdin_cfg=stdin_cfg)
    mode = settings["mode"]
    scope = settings["scope"]
    min_bytes = settings["min_bytes"]
    max_pages = settings["max_pages"]
    max_tokens = settings["max_tokens"]
    workers = settings["workers"]
    max_dim = settings["max_dim"]
    jsonl_mode = bool(getattr(args, "jsonl", False))

    if not args.dry_run and not settings["api_key"]:
        msg = (
            f"未配置阿里百炼 API Key。请设置环境变量 DASHSCOPE_API_KEY 或创建 {settings['config_path']} "
            '({"api_key":"sk-...","model":"qwen-vl-ocr"})。'
        )
        if jsonl_mode:
            print(
                json.dumps({"done": True, "task": "cloud-ocr", "error": msg}, ensure_ascii=False),
                flush=True,
            )
        else:
            print(msg, file=sys.stderr)
        return 2

    rows = query_candidates(db_path, mode, scope)
    tasks, pre_stats = build_page_tasks(
        rows, cache_dir, args.ocr_languages, min_bytes, max_pages, db_path=db_path
    )

    if args.dry_run:
        history = load_usage_history(usage_log)
        hist_pages = sum(int(item.get("pages_processed", 0) or 0) for item in history)
        hist_tokens = sum(int(item.get("total_tokens", 0) or 0) for item in history)
        per_page_est = round(hist_tokens / hist_pages) if hist_pages > 0 else 1400
        summary = {
            "dry_run": True,
            "mode": mode,
            "scope": scope,
            "db": str(db_path),
            "db_rows_matched": len(rows),
            "files_considered": pre_stats["files_considered"],
            "pages_to_process": len(tasks),
            "cache_hits": pre_stats["cache_hits"],
            "dedup_hits": pre_stats["dedup_hits"],
            "skipped_small": pre_stats["skipped_small"],
            "skipped_nonregular": pre_stats["skipped_nonregular"],
            "estimated_tokens": len(tasks) * per_page_est,
            "sample_targets": [{"path": str(t["path"]), "page": t["page"]} for t in tasks[:10]],
        }
        print(json.dumps(summary, ensure_ascii=False, indent=2))
        return 0

    started_at = dt.datetime.now(dt.timezone.utc).isoformat()
    cache_dir.mkdir(parents=True, exist_ok=True, mode=0o700)

    dedup_saved = 0
    for src_cache, target_cache, dedup_cache in pre_stats.get("reused_actions", ()):
        try:
            reused_text = ocr_cache.read(src_cache)
            if reused_text is None:
                raise OSError("OCR cache page unavailable")
            ocr_cache.save(target_cache, reused_text, OCR_CACHE_LIMIT_BYTES)
            if not dedup_cache.is_file():
                ocr_cache.save(dedup_cache, reused_text, OCR_CACHE_LIMIT_BYTES)
            dedup_saved += 1
        except Exception as exc:
            print(f"[跳过复用] {target_cache}: {exc}", file=sys.stderr)

    prompt_tokens = 0
    completion_tokens = 0
    total_tokens = 0
    pages_processed = 0
    errors = 0
    budget_stopped = False
    pause_requested = False

    def handle_sigterm(_signum, _frame):
        nonlocal pause_requested
        pause_requested = True

    old_sigterm = signal.signal(signal.SIGTERM, handle_sigterm)

    def emit_jsonl(payload: dict) -> None:
        print(json.dumps(payload, ensure_ascii=False, separators=(",", ":")), flush=True)

    def process_one(task: dict) -> tuple:
        if source_revision_for(task["path"]) != task["revision"]:
            raise OSError("source changed before OCR")
        if task["kind"] == "image":
            data_url = encode_image_jpeg_data_url(task["path"], max_dim)
        else:
            with tempfile.TemporaryDirectory(prefix="cloud-ocr-pdf-") as tmp:
                png = render_pdf_page_png(task["path"], task["page"], Path(tmp))
                data_url = encode_image_jpeg_data_url(png, max_dim)
        if source_revision_for(task["path"]) != task["revision"]:
            raise OSError("source changed while preparing OCR")
        return call_vision_ocr(data_url, settings)

    try:
        if tasks:
            if jsonl_mode:
                emit_jsonl(
                    {
                        "task": "cloud-ocr",
                        "phase": "running",
                        "processed": 0,
                        "total": len(tasks),
                        "path": str(tasks[0]["path"]),
                        "page": tasks[0]["page"],
                        "cacheHits": pre_stats["cache_hits"],
                        "dedupHits": dedup_saved,
                        "promptTokens": 0,
                        "completionTokens": 0,
                        "totalTokens": 0,
                        "errors": 0,
                    }
                )
            task_iter = iter(tasks)
            in_flight = {}
            with ThreadPoolExecutor(max_workers=workers) as pool:
                while True:
                    while len(in_flight) < workers and not budget_stopped and not pause_requested:
                        allowed = native_worker.request(
                            "cloud", dict(op="admit", limit=max_tokens, used=total_tokens)
                        )
                        if allowed is False or (max_tokens > 0 and total_tokens >= max_tokens):
                            budget_stopped = True
                            break
                        try:
                            task = next(task_iter)
                        except StopIteration:
                            break
                        fut = pool.submit(process_one, task)
                        in_flight[fut] = task
                    if not in_flight:
                        break
                    done, _ = wait(in_flight.keys(), return_when=FIRST_COMPLETED)
                    for fut in done:
                        task = in_flight.pop(fut)
                        try:
                            text, p_tok, c_tok, t_tok = fut.result()
                            prompt_tokens += p_tok
                            completion_tokens += c_tok
                            total_tokens += t_tok
                            if source_revision_for(task["path"]) != task["revision"]:
                                raise OSError("source changed during OCR")
                            # Keep ocr_cache's SQLite ledger strictly on the main thread.
                            ocr_cache.save(task["cache_path"], text, OCR_CACHE_LIMIT_BYTES)
                            for dup_target in task.get("duplicate_targets", ()):
                                ocr_cache.save(dup_target, text, OCR_CACHE_LIMIT_BYTES)
                                dedup_saved += 1
                            if task.get("dedup_path") is not None:
                                ocr_cache.save(task["dedup_path"], text, OCR_CACHE_LIMIT_BYTES)
                            pages_processed += 1
                        except Exception as exc:
                            errors += 1
                            print(
                                f"[跳过] {task['path']} (page={task['page']}): {exc}", file=sys.stderr
                            )
                        if jsonl_mode:
                            emit_jsonl(
                                {
                                    "task": "cloud-ocr",
                                    "phase": "running",
                                    "processed": pages_processed + errors,
                                    "total": len(tasks),
                                    "path": str(task["path"]),
                                    "page": task["page"],
                                    "cacheHits": pre_stats["cache_hits"],
                                    "dedupHits": dedup_saved,
                                    "promptTokens": prompt_tokens,
                                    "completionTokens": completion_tokens,
                                    "totalTokens": total_tokens,
                                    "errors": errors,
                                }
                            )
                        allowed = native_worker.request(
                            "cloud", dict(op="admit", limit=max_tokens, used=total_tokens)
                        )
                        if allowed is False or (max_tokens > 0 and total_tokens >= max_tokens):
                            budget_stopped = True
    finally:
        signal.signal(signal.SIGTERM, old_sigterm)

    finished_at = dt.datetime.now(dt.timezone.utc).isoformat()
    avg_tokens = round(total_tokens / pages_processed, 1) if pages_processed else 0.0
    record = append_usage_record(
        usage_log,
        {
            "run_id": uuid.uuid4().hex[:12],
            "started_at": started_at,
            "finished_at": finished_at,
            "model": settings["model"],
            "mode": mode,
            "scope": scope,
            "files_considered": pre_stats["files_considered"],
            "pages_processed": pages_processed,
            "cache_hits": pre_stats["cache_hits"],
            "dedup_hits": dedup_saved,
            "skipped_small": pre_stats["skipped_small"],
            "errors": errors,
            "prompt_tokens": prompt_tokens,
            "completion_tokens": completion_tokens,
            "total_tokens": total_tokens,
            "avg_tokens_per_page": avg_tokens,
            "budget_stopped": budget_stopped,
            "paused": pause_requested,
        },
    )
    if pause_requested:
        if jsonl_mode:
            emit_jsonl(
                {
                    "done": True,
                    "task": "cloud-ocr",
                    "paused": True,
                    "error": f"云端 OCR 已暂停（已完成 {pages_processed} 页并写入缓存，消耗 {total_tokens} tokens）",
                    "model": settings["model"],
                    "mode": mode,
                    "pagesProcessed": pages_processed,
                    "cacheHits": pre_stats["cache_hits"],
                    "dedupHits": dedup_saved,
                    "skippedSmall": pre_stats["skipped_small"],
                    "errors": errors,
                    "promptTokens": prompt_tokens,
                    "completionTokens": completion_tokens,
                    "totalTokens": total_tokens,
                    "avgTokensPerPage": avg_tokens,
                    "cumulativeTotalTokens": record["cumulative_total_tokens"],
                    "budgetStopped": budget_stopped,
                }
            )
        else:
            print(
                f"云端 OCR 已暂停：已完成 {pages_processed} 页，消耗 {total_tokens} tokens，累计 {record['cumulative_total_tokens']} tokens。"
            )
        return 1

    if jsonl_mode:
        emit_jsonl(
            {
                "done": True,
                "task": "cloud-ocr",
                "phase": "complete",
                "model": settings["model"],
                "mode": mode,
                "pagesProcessed": pages_processed,
                "cacheHits": pre_stats["cache_hits"],
                "dedupHits": dedup_saved,
                "skippedSmall": pre_stats["skipped_small"],
                "errors": errors,
                "promptTokens": prompt_tokens,
                "completionTokens": completion_tokens,
                "totalTokens": total_tokens,
                "avgTokensPerPage": avg_tokens,
                "cumulativeTotalTokens": record["cumulative_total_tokens"],
                "budgetStopped": budget_stopped,
            }
        )
    else:
        print(
            f"=== 本次阿里视觉 OCR 完成 ===\n"
            f"模型: {settings['model']} | 模式: {mode} | 成功页数: {pages_processed} | "
            f"缓存命中: {pre_stats['cache_hits']} | 去重复用: {dedup_saved} | 跳过小图: {pre_stats['skipped_small']} | 失败: {errors}\n"
            f"本次 Token 消耗: 总计 {total_tokens} (输入 {prompt_tokens} + 输出 {completion_tokens}) | "
            f"页均 {avg_tokens} tokens | 触发预算上限: {'是' if budget_stopped else '否'}\n"
            f"历史累计 Token: {record['cumulative_total_tokens']} | 明细日志: {usage_log}\n"
            f"提示: 结果已写入 ocr-cache，可在 AI空间点击「③ OCR补全」或增量建库直接零算力复用。"
        )
    return 0 if errors == 0 or pages_processed > 0 else 1


def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(description="阿里百炼视觉 OCR 加速工具（仅 OCR，含 Token 统计）")
    p.add_argument("--db", default=str(DEFAULT_DB_PATH), help="knowledge SQLite path")
    p.add_argument(
        "--cache-dir", default="", help="ocr-cache directory (default: <db.parent>/ocr-cache)"
    )
    p.add_argument("--usage-log", default="", help="token usage JSONL path")
    p.add_argument("--config", default="", help="alibaba-ocr.json config path")
    p.add_argument("--api-key", default="", help="DashScope API key (prefer DASHSCOPE_API_KEY)")
    p.add_argument("--base-url", default="", help="OpenAI-compatible base URL")
    p.add_argument("--model", default="", help="Vision OCR model (default: qwen-vl-ocr)")
    p.add_argument(
        "--mode", choices=["failed", "pending-pdfs", "pending-images", "all-pending"], default=None
    )
    p.add_argument("--scope", default=None, help="Only process files under this directory")
    p.add_argument("--min-bytes", type=int, default=None, help="Skip images smaller than N bytes")
    p.add_argument("--max-pages", type=int, default=None, help="Hard limit on pages per run")
    p.add_argument("--max-tokens", type=int, default=None, help="Hard token budget per run")
    p.add_argument("--workers", type=int, default=None, help="Concurrent Vision OCR requests (1-8)")
    p.add_argument("--max-dim", type=int, default=None, help="Max width/height px when resizing")
    p.add_argument(
        "--ocr-languages",
        default=os.environ.get("AI_SPACE_OCR_LANGUAGES", "chi_sim+eng"),
        help="Must match AI Space OCR language key for ocr-cache hits",
    )
    p.add_argument("--dry-run", action="store_true", help="List candidates without calling API")
    p.add_argument("--stats", action="store_true", help="Show per-run & cumulative token stats")
    p.add_argument("--jsonl", action="store_true", help="Emit JSONL progress for AI Space pipeline")
    p.add_argument(
        "--stdin-config",
        action="store_true",
        help="Read JSON {base_url, api_key, model} from stdin",
    )
    p.add_argument(
        "--discover-profiles",
        action="store_true",
        help="Discover AI小站 / CC Switch provider profiles",
    )
    p.add_argument(
        "--list-models", action="store_true", help="Fetch available models from base_url/models"
    )
    p.add_argument(
        "--test-vision", action="store_true", help="Send a tiny test image to verify OCR support"
    )
    return p


def main() -> int:
    args = build_parser().parse_args()
    return run_ocr_accelerator(args)


if __name__ == "__main__":
    raise SystemExit(main())
