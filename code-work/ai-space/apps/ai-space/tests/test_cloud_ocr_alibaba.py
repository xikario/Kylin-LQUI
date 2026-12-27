"""Tests for Alibaba Cloud Vision OCR accelerator and ocr-cache integration."""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import io
import json
import os
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile
from threading import Thread
import unittest
from unittest import mock

from PIL import Image

SCRIPTS = Path(__file__).resolve().parents[1] / "scripts"
sys.path.insert(0, str(SCRIPTS))
import cloud_ocr_alibaba as cloud_ocr
import smart_space_extract as extract
import smart_space_knowledge as worker


def make_png(path: Path, size=(640, 480), color=(240, 240, 240)) -> None:
    buf = io.BytesIO()
    Image.new("RGB", size, color).save(buf, format="PNG")
    # Ensure >= 30 KB if caller wants to pass min_bytes or let caller pass --min-bytes
    path.write_bytes(buf.getvalue())


class CloudOcrSettingsTests(unittest.TestCase):
    def test_credentials_stay_with_their_endpoint(self):
        with tempfile.TemporaryDirectory() as root:
            config = Path(root) / "ocr.json"
            config.write_text(json.dumps({"base_url": "https://ui.example/v1", "api_key": "ui-key"}), encoding="utf-8")
            args = cloud_ocr.build_parser().parse_args(["--config", str(config)])

            def pair(stdin_cfg=None):
                settings = cloud_ocr.load_settings(args, stdin_cfg)
                return settings["api_key"], settings["base_url"]

            with mock.patch.dict(os.environ, {"DASHSCOPE_API_KEY": "env-key"}, clear=True):
                self.assertEqual(pair(), ("env-key", cloud_ocr.DEFAULT_BASE_URL))
                os.environ["DASHSCOPE_BASE_URL"] = "https://env.example/v1/models"
                self.assertEqual(pair(), ("env-key", "https://env.example/v1"))
                self.assertEqual(pair({"api_key": "preview-key", "base_url": "https://preview.example/v1"}),
                                 ("preview-key", "https://preview.example/v1"))
                self.assertEqual(pair({"base_url": "https://preview.example/v1"}),
                                 ("", "https://preview.example/v1"))
                args.base_url = "https://other.example/v1"
                self.assertEqual(pair(), ("", args.base_url))
                args.api_key = "explicit-key"
                self.assertEqual(pair(), ("explicit-key", args.base_url))
                del os.environ["DASHSCOPE_API_KEY"]
                args.base_url = args.api_key = ""
                self.assertEqual(pair(), ("ui-key", "https://ui.example/v1"))

    def test_http_is_limited_to_exact_loopback_hosts(self):
        for url in ("https://service.example/v1", "http://127.0.0.1:5000/v1",
                    "http://localhost/v1", "http://[::1]:5000/v1"):
            self.assertEqual(cloud_ocr._validate_remote_url(url), url)
        for url in ("http://192.168.1.2/v1", "http://127.0.0.2/v1", "http://localhost.example/v1"):
            with self.subTest(url=url), mock.patch.object(cloud_ocr, "_urlopen_no_redirect") as send:
                with self.assertRaisesRegex(ValueError, "必须使用 https://"):
                    cloud_ocr.fetch_remote_models(url, "fixture-key")
                send.assert_not_called()


class CloudOcrAlibabaTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="cloud-ocr-test-")
        self.root = Path(self.temp.name)
        self.db_path = self.root / "knowledge" / "smart-space-knowledge.sqlite"
        self.cache_dir = self.root / "knowledge" / "ocr-cache"
        self.usage_log = self.root / "knowledge" / "cloud-ocr-usage.jsonl"
        self.docs = self.root / "docs"
        self.docs.mkdir(parents=True)

        self.img1 = self.docs / "invoice1.png"
        self.img2 = self.docs / "invoice2.png"
        self.small = self.docs / "tiny.png"
        make_png(self.img1, size=(1200, 900), color=(240, 240, 240))
        make_png(self.img2, size=(1200, 900), color=(220, 235, 245))
        make_png(self.small, size=(16, 16))
        # Pad pngs? Better pass --min-bytes 1000 for deterministic size or pad bytes;
        # use --min-bytes=len(small)+10 in tests so real PIL images are clean.

        db = worker.open_db(str(self.db_path))
        for idx, p in enumerate((self.img1, self.img2, self.small), 1):
            st = p.stat()
            db.execute(
                "INSERT INTO documents(id,path,root,name,category,suffix,modified_ms,size,content_hash) VALUES(?,?,?,?,?,?,?,?,?)",
                (
                    idx,
                    str(p),
                    str(self.docs),
                    p.name,
                    "image",
                    "png",
                    st.st_mtime_ns // 1_000_000,
                    st.st_size,
                    "",
                ),
            )
            db.execute(
                "INSERT INTO extraction_state(document_id,source_signature,parser_version,status,issues_json,source_kind,indexed_chars,extracted_blocks,attempted_at) VALUES(?,?,?,?,?,?,?,?,?)",
                (
                    idx,
                    "sig",
                    "structured-1",
                    "partial",
                    '["image_needs_ocr"]',
                    "image",
                    0,
                    0,
                    "2026-12-15T00:00:00",
                ),
            )
        db.commit()
        db.close()

        self.requests = []
        self.reject_enable_thinking = False
        test_case = self

        class Handler(BaseHTTPRequestHandler):
            def do_GET(self):
                if self.path.endswith("/models"):
                    data = json.dumps(
                        {
                            "data": [
                                {"id": "glm-5"},
                                {"id": "qwen3.8-flash"},
                                {"id": "deepseek-v4.1-flash"},
                            ]
                        }
                    ).encode("utf-8")
                    self.send_response(200)
                    self.send_header("Content-Type", "application/json")
                    self.send_header("Content-Length", str(len(data)))
                    self.end_headers()
                    self.wfile.write(data)
                    return
                self.send_response(404)
                self.end_headers()

            def do_POST(self):
                length = int(self.headers.get("Content-Length", "0"))
                payload = json.loads(self.rfile.read(length).decode("utf-8"))
                test_case.requests.append(payload)
                if test_case.reject_enable_thinking and "enable_thinking" in payload:
                    err = json.dumps(
                        {
                            "error": {
                                "code": "invalid_parameter_error",
                                "message": "enable_thinking not supported",
                            }
                        }
                    ).encode("utf-8")
                    self.send_response(400)
                    self.send_header("Content-Type", "application/json")
                    self.send_header("Content-Length", str(len(err)))
                    self.end_headers()
                    self.wfile.write(err)
                    return
                resp = {
                    "choices": [{"message": {"content": "发票号码：NO-20261215\n金额：1000元"}}],
                    "usage": {"prompt_tokens": 320, "completion_tokens": 45, "total_tokens": 365},
                }
                data = json.dumps(resp).encode("utf-8")
                self.send_response(200)
                self.send_header("Content-Type", "application/json")
                self.send_header("Content-Length", str(len(data)))
                self.end_headers()
                self.wfile.write(data)

            def log_message(self, *args):
                pass

        self.server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        self.thread = Thread(target=self.server.serve_forever, daemon=True)
        self.thread.start()
        self.base_url = f"http://127.0.0.1:{self.server.server_port}/v1"

    def tearDown(self):
        self.server.shutdown()
        self.server.server_close()
        self.thread.join(timeout=2)
        self.temp.cleanup()

    def run_cli(self, *extra):
        env = dict(os.environ, DASHSCOPE_API_KEY="test-key-secret", DASHSCOPE_BASE_URL=self.base_url)
        return subprocess.run(
            [
                sys.executable,
                str(SCRIPTS / "cloud_ocr_alibaba.py"),
                "--db",
                str(self.db_path),
                "--cache-dir",
                str(self.cache_dir),
                "--usage-log",
                str(self.usage_log),
                "--base-url",
                self.base_url,
                "--min-bytes",
                str(self.small.stat().st_size + 10),
                *map(str, extra),
            ],
            env=env,
            capture_output=True,
            text=True,
            timeout=30,
        )

    def test_dry_run_ocr_cache_reuse_and_token_stats(self):
        # 1. Dry run makes zero API calls
        dry = self.run_cli("--mode", "pending-images", "--dry-run")
        self.assertEqual(dry.returncode, 0, dry.stderr)
        dry_json = json.loads(dry.stdout)
        self.assertEqual(dry_json["pages_to_process"], 2)
        self.assertEqual(dry_json["skipped_small"], 1)
        self.assertEqual(len(self.requests), 0)

        # 2. First run with max-tokens=300 processes 1 image (1 worker) then stops at budget
        res1 = self.run_cli("--mode", "pending-images", "--workers", "1", "--max-tokens", "300")
        self.assertEqual(res1.returncode, 0, res1.stderr)
        self.assertEqual(len(self.requests), 1)
        self.assertIn("总计 365", res1.stdout)
        self.assertIn("触发预算上限: 是", res1.stdout)
        self.assertNotIn("test-key-secret", res1.stdout + res1.stderr)

        # Verify Extraction(..., ocr=True) hits the written ocr-cache WITHOUT tesseract
        with mock.patch.dict(
            os.environ, AI_SPACE_OCR_CACHE_DIR=str(self.cache_dir)
        ), mock.patch.object(
            extract.shutil, "which", return_value="/usr/bin/mock-tesseract"
        ), mock.patch.object(
            extract, "run_to_file", side_effect=AssertionError("must hit cache")
        ):
            blocks = list(extract.Extraction(self.img1, ocr=True))
        self.assertEqual(len(blocks), 1)
        self.assertIn("NO-20261215", blocks[0][1])

        # 3. Second run hits cache on img1 and processes img2 only
        res2 = self.run_cli("--mode", "pending-images", "--workers", "1", "--max-tokens", "5000")
        self.assertEqual(res2.returncode, 0, res2.stderr)
        self.assertEqual(len(self.requests), 2)
        self.assertIn("缓存命中: 1", res2.stdout)
        self.assertIn("历史累计 Token: 730", res2.stdout)

        # 4. Third run has all cached -> 0 API requests
        res3 = self.run_cli("--mode", "pending-images")
        self.assertEqual(res3.returncode, 0, res3.stderr)
        self.assertEqual(len(self.requests), 2)
        self.assertIn("本次 Token 消耗: 总计 0", res3.stdout)

        # 5. --stats shows cumulative usage without calling API
        stats = self.run_cli("--stats")
        self.assertEqual(stats.returncode, 0, stats.stderr)
        self.assertIn("历史运行次数: 3", stats.stdout)
        self.assertIn("累计 Token: 730", stats.stdout)

    def test_knowledge_jobs_cloud_ocr_pipeline_batching(self):
        pipe_dir = self.root / "pipeline_dir"
        pipe_dir.mkdir()
        cfg_path = self.root / "alibaba-ocr.json"
        cfg_path.write_text(
            json.dumps(
                {
                    "enabled": True,
                    "api_key": "test-key-secret",
                    "base_url": self.base_url,
                    "model": "qwen-vl-ocr",
                    "mode": "pending-images",
                    "scope": "",
                    "min_bytes": self.small.stat().st_size + 10,
                    "max_pages": 1,
                    "max_tokens": 5000,
                    "workers": 1,
                    "cache_only_local": True,
                }
            ),
            encoding="utf-8",
        )
        env = dict(
            os.environ,
            XDG_CONFIG_HOME=str(self.root / "xdg_cfg"),
            XDG_DATA_HOME=str(self.root / "xdg_data"),
        )
        base_cmd = [
            sys.executable,
            str(SCRIPTS / "knowledge_jobs.py"),
            "--directory",
            str(pipe_dir),
            "--roots-json",
            json.dumps([str(self.docs)]),
            "--include-extensions-json",
            json.dumps(["png"]),
            "--reserve-gib",
            "0.01",
            "--max-gib",
            "32",
        ]
        init_res = subprocess.run(base_cmd, env=env, capture_output=True, text=True, timeout=60)
        self.assertEqual(init_res.returncode, 0, init_res.stderr + init_res.stdout)

        def run_ocr_stage():
            res = subprocess.run(
                base_cmd + ["--ocr-only", "--cloud-ocr-config", str(cfg_path)],
                env=env,
                capture_output=True,
                text=True,
                timeout=60,
            )
            self.assertEqual(res.returncode, 0, res.stderr + res.stdout)
            return [json.loads(line) for line in res.stdout.splitlines() if line.strip()]

        # Batch 1: processes 1 image via cloud OCR, ingests into SQLite, keeps 2nd pending
        ev1 = run_ocr_stage()
        done1 = ev1[-1]
        self.assertEqual(done1["cloudOcr"]["pagesProcessed"], 1)
        self.assertEqual(done1["cloudOcr"]["totalTokens"], 365)
        self.assertEqual(done1["cloudOcr"]["cumulativeTotalTokens"], 365)
        self.assertEqual(done1["extractionStates"].get("complete"), 1)
        self.assertEqual(done1["extractionStates"].get("partial"), 2)  # img2 + tiny.png

        # Search verifies cloud OCR text is immediately searchable in FTS5
        import knowledge_library as lib

        search_res = lib.search_one(pipe_dir / "smart-space-knowledge.sqlite", "NO-20261215")
        self.assertEqual(len(search_res["results"]), 1)

        # Batch 2: picks up img2 automatically and accumulates tokens to 730
        ev2 = run_ocr_stage()
        done2 = ev2[-1]
        self.assertEqual(done2["cloudOcr"]["pagesProcessed"], 1)
        self.assertEqual(done2["cloudOcr"]["cumulativeTotalTokens"], 730)
        self.assertEqual(done2["extractionStates"].get("complete"), 2)
        self.assertEqual(done2["extractionStates"].get("partial"), 1)  # only tiny.png remains

    def test_discover_ai_station_profiles_and_normalize_url(self):
        fake_home = self.root / "fake_home"
        (fake_home / ".config/liquid-cli").mkdir(parents=True)
        (fake_home / ".config/liquid-cli/settings.json").write_text(
            json.dumps(
                {
                    "backend": "deepseek",
                    "backendProfiles": {
                        "deepseek": {"model": '["aliyun-token-plan","deepseek-v4.1-flash-1017"]'}
                    },
                }
            ),
            encoding="utf-8",
        )
        (fake_home / ".cc-switch").mkdir(parents=True)
        cc_db = fake_home / ".cc-switch/cc-switch.db"
        conn = sqlite3.connect(str(cc_db))
        conn.execute(
            "CREATE TABLE providers (app_type TEXT, id TEXT, name TEXT, settings_config TEXT, is_current INTEGER, sort_index INTEGER)"
        )
        conn.execute(
            "INSERT INTO providers VALUES (?,?,?,?,?,?)",
            (
                "dsh",
                "aliyun-token-plan",
                "阿里云百炼 Token Plan",
                json.dumps(
                    {
                        "options": {
                            "baseURL": "https://token-plan.cn-beijing.maas.aliyuncs.com/compatible-mode/v1",
                            "apiKey": "sk-sp-test-token-1234",
                        },
                        "models": {"deepseek-v4.1-flash": {}, "qwen3.8-flash": {}},
                    }
                ),
                1,
                0,
            ),
        )
        conn.execute(
            "INSERT INTO providers VALUES (?,?,?,?,?,?)",
            (
                "claude",
                "claude-tp",
                "百炼 Claude",
                json.dumps(
                    {
                        "model": "deepseek-v4.1-flash",
                        "env": {
                            "ANTHROPIC_BASE_URL": "https://token-plan.cn-beijing.maas.aliyuncs.com/apps/anthropic",
                            "ANTHROPIC_AUTH_TOKEN": "sk-sp-other-5678",
                        },
                    }
                ),
                0,
                1,
            ),
        )
        conn.commit()
        conn.close()

        profiles = cloud_ocr.discover_ai_station_profiles(home=fake_home)
        self.assertEqual(len(profiles), 2)
        self.assertEqual(
            profiles[0]["base_url"],
            "https://token-plan.cn-beijing.maas.aliyuncs.com/compatible-mode/v1",
        )
        self.assertEqual(profiles[0]["default_model"], "deepseek-v4.1-flash-1017")
        self.assertTrue(profiles[0]["active"])
        self.assertEqual(
            profiles[1]["base_url"],
            "https://token-plan.cn-beijing.maas.aliyuncs.com/compatible-mode/v1",
        )

    def test_list_models_test_vision_and_disable_thinking_fallback(self):
        # Verify --list-models ranks recommended vision/OCR models first
        list_res = subprocess.run(
            [
                sys.executable,
                str(SCRIPTS / "cloud_ocr_alibaba.py"),
                "--list-models",
                "--stdin-config",
            ],
            input=json.dumps({"base_url": self.base_url, "api_key": "test-key-secret"}),
            capture_output=True,
            text=True,
            timeout=20,
        )
        self.assertEqual(list_res.returncode, 0, list_res.stderr + list_res.stdout)
        list_json = json.loads(list_res.stdout)
        self.assertTrue(list_json["ok"])
        self.assertEqual(list_json["models"], ["deepseek-v4.1-flash", "qwen3.8-flash", "glm-5"])

        # Verify --test-vision passes enable_thinking=False for deepseek-v4.1-flash
        test_res = subprocess.run(
            [
                sys.executable,
                str(SCRIPTS / "cloud_ocr_alibaba.py"),
                "--test-vision",
                "--stdin-config",
            ],
            input=json.dumps(
                {
                    "base_url": self.base_url,
                    "api_key": "test-key-secret",
                    "model": "deepseek-v4.1-flash",
                    "disable_thinking": True,
                }
            ),
            capture_output=True,
            text=True,
            timeout=20,
        )
        self.assertEqual(test_res.returncode, 0, test_res.stderr + test_res.stdout)
        test_json = json.loads(test_res.stdout)
        self.assertTrue(test_json["ok"])
        self.assertEqual(self.requests[-1].get("enable_thinking"), False)

        # Verify automatic HTTP 400 fallback when model rejects enable_thinking=False
        self.reject_enable_thinking = True
        text, _p, _c, _t = cloud_ocr.call_vision_ocr(
            "data:image/jpeg;base64,AAAA",
            {
                "base_url": self.base_url,
                "api_key": "test-key-secret",
                "model": "deepseek-v4.1-flash",
                "disable_thinking": True,
            },
        )
        self.assertIn("NO-20261215", text)
        self.assertNotIn("enable_thinking", self.requests[-1])

    def test_multi_worker_saves_all_pages_without_sqlite_thread_error(self):
        # Populate 8 pending PNG documents so 4 worker threads execute concurrently.
        db = worker.open_db(str(self.db_path))
        extra_imgs = []
        for idx in range(10, 18):
            p = self.docs / f"batch_{idx}.png"
            make_png(p, size=(1000, 800), color=(180 + idx, 210, 225))
            st = p.stat()
            db.execute(
                "INSERT INTO documents(id,path,root,name,category,suffix,modified_ms,size,content_hash) VALUES(?,?,?,?,?,?,?,?,?)",
                (
                    idx,
                    str(p),
                    str(self.docs),
                    p.name,
                    "image",
                    "png",
                    st.st_mtime_ns // 1_000_000,
                    st.st_size,
                    "",
                ),
            )
            db.execute(
                "INSERT INTO extraction_state(document_id,source_signature,parser_version,status,issues_json,source_kind,indexed_chars,extracted_blocks,attempted_at) VALUES(?,?,?,?,?,?,?,?,?)",
                (
                    idx,
                    "sig",
                    "structured-1",
                    "partial",
                    '["image_needs_ocr"]',
                    "image",
                    0,
                    0,
                    "2026-12-15T00:00:00",
                ),
            )
            extra_imgs.append(p)
        db.commit()
        db.close()

        res = self.run_cli(
            "--mode",
            "pending-images",
            "--scope",
            str(self.docs),
            "--workers",
            "4",
            "--max-pages",
            "20",
            "--max-tokens",
            "50000",
        )
        self.assertEqual(res.returncode, 0, res.stderr + res.stdout)
        entries = cloud_ocr.load_usage_history(self.usage_log)
        last = entries[-1]
        self.assertEqual(last["pages_processed"], 10)
        self.assertEqual(last["errors"], 0)
        cache_files = [p for p in self.cache_dir.glob("*.txt") if p.is_file()]
        self.assertEqual(len(cache_files), 10)
        for p in extra_imgs:
            self.assertTrue(
                cloud_ocr.cache_path_for(p, "image", self.cache_dir, "chi_sim+eng").is_file()
            )

    def test_content_hash_dedup_intra_batch_cross_run_and_sibling_cache(self):
        dedup_dir = self.root / "wechat_copies"
        (dedup_dir / "2026-11").mkdir(parents=True)
        (dedup_dir / "2026-12").mkdir(parents=True)

        copy_a = dedup_dir / "2026-11" / "invite.png"
        copy_b = dedup_dir / "2026-11" / "invite(1).png"
        make_png(copy_a, size=(1100, 850), color=(212, 228, 240))
        copy_b.write_bytes(copy_a.read_bytes())

        db = worker.open_db(str(self.db_path))
        for idx, p in ((101, copy_a), (102, copy_b)):
            st = p.stat()
            db.execute(
                "INSERT INTO documents(id,path,root,name,category,suffix,modified_ms,size,content_hash) VALUES(?,?,?,?,?,?,?,?,?)",
                (
                    idx,
                    str(p),
                    str(dedup_dir),
                    p.name,
                    "image",
                    "png",
                    st.st_mtime_ns // 1_000_000,
                    st.st_size,
                    "",
                ),
            )
            db.execute(
                "INSERT INTO extraction_state(document_id,source_signature,parser_version,status,issues_json,source_kind,indexed_chars,extracted_blocks,attempted_at) VALUES(?,?,?,?,?,?,?,?,?)",
                (
                    idx,
                    "sig",
                    "structured-1",
                    "partial",
                    '["image_needs_ocr"]',
                    "image",
                    0,
                    0,
                    "2026-12-15T00:00:00",
                ),
            )
        db.commit()
        db.close()

        # 1. Dry-run detects intra-batch content duplicate at 0 tokens
        dry = self.run_cli("--mode", "pending-images", "--scope", str(dedup_dir), "--dry-run")
        self.assertEqual(dry.returncode, 0, dry.stderr)
        dry_obj = json.loads(dry.stdout)
        self.assertEqual(dry_obj["files_considered"], 2)
        self.assertEqual(dry_obj["pages_to_process"], 1)
        self.assertEqual(dry_obj["dedup_hits"], 1)
        self.assertEqual(len(self.requests), 0)

        # 2. Batch 1 calls Vision API only ONCE (even with max-pages=1!) and caches BOTH copies
        res1 = self.run_cli(
            "--mode", "pending-images", "--scope", str(dedup_dir), "--max-pages", "1"
        )
        self.assertEqual(res1.returncode, 0, res1.stderr)
        self.assertEqual(len(self.requests), 1)
        self.assertTrue(
            cloud_ocr.cache_path_for(copy_a, "image", self.cache_dir, "chi_sim+eng").is_file()
        )
        self.assertTrue(
            cloud_ocr.cache_path_for(copy_b, "image", self.cache_dir, "chi_sim+eng").is_file()
        )
        last1 = cloud_ocr.load_usage_history(self.usage_log)[-1]
        self.assertEqual(last1["pages_processed"], 1)
        self.assertEqual(last1["dedup_hits"], 1)

        # 3. Cross-run via by-content cache: copy_c reuses at 0 API calls
        copy_c = dedup_dir / "2026-12" / "invite_forwarded.png"
        copy_c.write_bytes(copy_a.read_bytes())
        db = worker.open_db(str(self.db_path))
        st_c = copy_c.stat()
        db.execute(
            "INSERT INTO documents(id,path,root,name,category,suffix,modified_ms,size,content_hash) VALUES(?,?,?,?,?,?,?,?,?)",
            (
                103,
                str(copy_c),
                str(dedup_dir),
                copy_c.name,
                "image",
                "png",
                st_c.st_mtime_ns // 1_000_000,
                st_c.st_size,
                "",
            ),
        )
        db.execute(
            "INSERT INTO extraction_state(document_id,source_signature,parser_version,status,issues_json,source_kind,indexed_chars,extracted_blocks,attempted_at) VALUES(?,?,?,?,?,?,?,?,?)",
            (
                103,
                "sig",
                "structured-1",
                "partial",
                '["image_needs_ocr"]',
                "image",
                0,
                0,
                "2026-12-15T00:00:00",
            ),
        )
        db.commit()
        db.close()

        res2 = self.run_cli("--mode", "pending-images", "--scope", str(dedup_dir))
        self.assertEqual(res2.returncode, 0, res2.stderr)
        self.assertEqual(len(self.requests), 1)
        self.assertTrue(
            cloud_ocr.cache_path_for(copy_c, "image", self.cache_dir, "chi_sim+eng").is_file()
        )
        last2 = cloud_ocr.load_usage_history(self.usage_log)[-1]
        self.assertEqual(last2["pages_processed"], 0)
        self.assertEqual(last2["dedup_hits"], 1)
        self.assertEqual(last2["total_tokens"], 0)

        # 4. Sibling fallback for pre-upgrade ocr-cache entries (when by-content was not written yet)
        import shutil as _shutil

        _shutil.rmtree(self.cache_dir / "by-content", ignore_errors=True)
        cloud_ocr.ocr_cache._CACHES.clear()
        copy_d = dedup_dir / "2026-12" / "invite_legacy_reuse.png"
        copy_d.write_bytes(copy_a.read_bytes())
        db = worker.open_db(str(self.db_path))
        st_d = copy_d.stat()
        db.execute(
            "INSERT INTO documents(id,path,root,name,category,suffix,modified_ms,size,content_hash) VALUES(?,?,?,?,?,?,?,?,?)",
            (
                104,
                str(copy_d),
                str(dedup_dir),
                copy_d.name,
                "image",
                "png",
                st_d.st_mtime_ns // 1_000_000,
                st_d.st_size,
                "",
            ),
        )
        db.execute(
            "INSERT INTO extraction_state(document_id,source_signature,parser_version,status,issues_json,source_kind,indexed_chars,extracted_blocks,attempted_at) VALUES(?,?,?,?,?,?,?,?,?)",
            (
                104,
                "sig",
                "structured-1",
                "partial",
                '["image_needs_ocr"]',
                "image",
                0,
                0,
                "2026-12-15T00:00:00",
            ),
        )
        db.commit()
        db.close()

        res3 = self.run_cli("--mode", "pending-images", "--scope", str(dedup_dir))
        self.assertEqual(res3.returncode, 0, res3.stderr)
        self.assertEqual(len(self.requests), 1)
        self.assertTrue(
            cloud_ocr.cache_path_for(copy_d, "image", self.cache_dir, "chi_sim+eng").is_file()
        )
        last3 = cloud_ocr.load_usage_history(self.usage_log)[-1]
        self.assertEqual(last3["dedup_hits"], 1)
        self.assertEqual(last3["total_tokens"], 0)

    def test_query_candidates_skips_unseen_documents(self):
        db = worker.open_db(str(self.db_path))
        db.execute(
            "INSERT OR REPLACE INTO document_availability(document_id,status,absent_since) VALUES(1,'present','')"
        )
        db.execute(
            "INSERT OR REPLACE INTO document_availability(document_id,status,absent_since) VALUES(2,'unseen','2026-12-01T00:00:00Z')"
        )
        db.commit()
        db.close()
        rows = cloud_ocr.query_candidates(self.db_path, "pending-images", str(self.docs))
        ids = {row[0] for row in rows}
        self.assertIn(1, ids)
        self.assertNotIn(2, ids)


if __name__ == "__main__":
    unittest.main()
