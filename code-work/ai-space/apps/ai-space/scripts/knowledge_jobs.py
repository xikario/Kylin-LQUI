#!/usr/bin/env python3
"""Explicit, resumable manifest -> text -> optional resource-limited OCR job."""
import argparse
import contextlib
import fcntl
import json
import resource
import native_worker
import sqlite3
from job_scheduler import StageQueue
import os
from pathlib import Path
import signal
import selectors
import subprocess
import sys
import time
from knowledge_library import (
    storage_plan,
    guard_storage,
    emit,
    registry_write,
    manifest,
    open_readonly,
    stats,
    document_ids,
    ignored_ids,
    StorageLimitError,
)

STRAY_LINE_REPORT_LIMIT = 20


def forward_stage_output(process, check_resources, on_done=None):
    """Forward bounded JSONL and retain the worker's actionable final error."""
    buffer = b""
    last_error = {}
    next_check = 0.0
    last_activity = time.monotonic()
    last_progress = {}
    stray_lines = 0

    def line(value):
        nonlocal last_error, last_activity, last_progress, stray_lines
        if not value.strip():
            return
        try:
            payload = json.loads(value)
        except ValueError:
            payload = None
        if not isinstance(payload, dict):
            # Third-party parsers may print diagnostics to stdout. They are
            # not protocol events and must not fail a long, resumable build.
            stray_lines += 1
            if stray_lines <= STRAY_LINE_REPORT_LIMIT:
                sys.stderr.write(
                    "AI空间: 已忽略后台阶段的非协议输出: %s\n" % value[:200].decode("utf-8", "replace").rstrip()
                )
            return
        emit(**payload)
        last_activity = time.monotonic()
        if payload.get("task") == "build" and "processed" in payload and not payload.get("done"):
            last_progress = payload
        elif payload.get("done"):
            last_progress = {}
            if on_done is not None:
                on_done(payload)
        if payload.get("done") and payload.get("error"):
            last_error = payload

    with selectors.DefaultSelector() as selector, process.stdout:
        os.set_blocking(process.stdout.fileno(), False)
        selector.register(process.stdout, selectors.EVENT_READ)
        while True:
            if process.poll() is None and time.monotonic() >= next_check:
                check_resources()
                next_check = time.monotonic() + 1
                if last_progress and time.monotonic() - last_activity >= 5:
                    emit(**dict(last_progress, phase="heartbeat", waitingForWorker=True))
                    last_activity = time.monotonic()
            events = selector.select(1.0 if process.poll() is None else 0)
            for key, unused in events:
                chunk = os.read(key.fd, 65536)
                if not chunk:
                    selector.unregister(key.fileobj)
                    continue
                buffer += chunk
                while b"\n" in buffer:
                    value, buffer = buffer.split(b"\n", 1)
                    if len(value) > 1024 * 1024:
                        raise ValueError("后台阶段单条响应过大")
                    line(value)
                if len(buffer) > 1024 * 1024:
                    raise ValueError("后台阶段单条响应过大")
            if process.poll() is not None and not events:
                break
        if buffer:
            line(buffer)
    return last_error


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--directory", required=True)
    parser.add_argument("--roots-json", required=True)
    parser.add_argument("--previous-db")
    parser.add_argument("--provider-config", default="")
    parser.add_argument("--provider-approval", default="")
    parser.add_argument("--chunk-size", type=int, default=1200)
    parser.add_argument("--overlap", type=int, default=120)
    parser.add_argument("--exclude-roots-json", default="[]")
    parser.add_argument("--include-extensions-json", default="[]")
    parser.add_argument("--ocr", action="store_true")
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--ocr-only", action="store_true")
    modes.add_argument("--manifest-only", action="store_true")
    modes.add_argument("--text-only", action="store_true")
    modes.add_argument(
        "--retry-documents-json",
        default="",
        help="retry only selected existing failed/ignored document IDs",
    )
    parser.add_argument(
        "--retry-db", default="", help="exact personal database selected in the failure list"
    )
    parser.add_argument("--reserve-gib", type=float, default=2)
    parser.add_argument("--max-gib", type=float, default=32)
    parser.add_argument("--ocr-cpu", type=int, default=25)
    parser.add_argument("--ocr-memory", type=int, default=1024)
    parser.add_argument(
        "--ocr-languages", default=os.environ.get("AI_SPACE_OCR_LANGUAGES", "chi_sim+eng")
    )
    parser.add_argument("--cloud-ocr-config", default="")
    args = parser.parse_args()
    queue = StageQueue(args)
    previous_handlers = {
        sig: signal.signal(sig, queue.cancel) for sig in (signal.SIGTERM, signal.SIGINT)
    }
    process = None
    temp_session = None
    try:
        os.environ["AI_SPACE_OCR_LANGUAGES"] = args.ocr_languages
        from ocr_environment import languages

        languages()
        directory = Path(args.directory).expanduser().resolve()
        if args.retry_db and not args.retry_documents_json:
            raise ValueError("--retry-db requires a selected-document retry")
        storage_plan(directory, 0, args.reserve_gib, args.max_gib)
        roots = json.loads(args.roots_json)
        if not args.retry_documents_json and (
            not isinstance(roots, list)
            or not roots
            or any(not isinstance(p, str) or not Path(p).is_dir() for p in roots)
        ):
            raise ValueError("Select existing source folders before building")
        if not isinstance(roots, list) or any(not isinstance(p, str) for p in roots):
            raise ValueError("资料目录必须是路径列表")
        if any(
            Path(p).resolve() == directory or directory in Path(p).resolve().parents for p in roots
        ):
            raise ValueError(
                "Choose a dedicated knowledge directory that does not contain your source folders"
            )
        # Prevent recursive self-indexing and accidentally pruning a shared pack.
        excluded = json.loads(args.exclude_roots_json)
        extensions = json.loads(args.include_extensions_json)
        if not isinstance(excluded, list) or any(not isinstance(p, str) for p in excluded):
            raise ValueError("排除目录必须是路径列表")
        if not isinstance(extensions, list) or any(not isinstance(p, str) for p in extensions):
            raise ValueError("文件类型必须是扩展名列表")
        excludes = excluded + [str(directory)]
        directory.mkdir(parents=True, exist_ok=True)
        lock = open(str(directory / ".pipeline.lock"), "a")
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        catalog = directory / "catalog"
        catalog.mkdir(exist_ok=True)
        temporary = directory / "temporary"
        temporary.mkdir(exist_ok=True)
        database = directory / "smart-space-knowledge.sqlite"
        if args.retry_db:
            database = Path(args.retry_db).expanduser().resolve()
            if database.parent != directory:
                raise ValueError(
                    "Retry database must be on the selected knowledge storage directory"
                )
        index = catalog / "index.json"
        index_stream = Path(str(index) + ".ui.bin.gz")
        from job_recovery import JobSession

        temp_session = JobSession(temporary)
        if temp_session.recovered or temp_session.retained:
            emit(
                task="pipeline",
                phase="recovery",
                recoveredTemporarySessions=temp_session.recovered,
                retainedTemporarySessions=temp_session.retained,
                message="已检查上次未正常结束任务的临时目录；正式知识库未被清理",
            )

        env = dict(
            os.environ,
            TMPDIR=temp_session.name,
            AI_SPACE_STORAGE_DIRECTORY=str(directory),
            AI_SPACE_RESERVE_GIB=str(args.reserve_gib),
            AI_SPACE_MAX_GIB=str(args.max_gib),
            AI_SPACE_OCR_CPU_PERCENT=str(args.ocr_cpu),
            AI_SPACE_OCR_MEMORY_MB=str(args.ocr_memory),
            AI_SPACE_OCR_CACHE_DIR=str(directory / "ocr-cache"),
        )
        scripts = Path(__file__).resolve().parent

        try:
            os.nice(15)
        except OSError:
            pass
        import shutil

        if shutil.which("ionice"):
            subprocess.run(
                ["ionice", "-c", "3", "-p", str(os.getpid())],
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
                check=False,
            )

        def run(stage, command):
            nonlocal process
            storage_plan(directory, 0, args.reserve_gib, args.max_gib)
            budget = queue.start(stage)
            temp_session.stage(stage)
            memory = budget["memory"] * 1024 ** 2
            env["AI_SPACE_RUST_THREADS"] = str(budget["threads"])
            emit(
                task="pipeline",
                stage=stage,
                phase="start",
                schedulerBackend=queue.backend,
                rustThreads=budget["threads"],
                memoryMiB=budget["memory"],
            )
            if queue.state["cancel"]:
                queue.poll()

            def worker_limits():
                resource.setrlimit(resource.RLIMIT_AS, (memory, memory))

            argv = [sys.executable, *map(str, command)]
            use_native = queue.backend == "rust" and native_worker.request("capabilities") == 2
            if use_native:
                argv = [str(native_worker.BINARY), "--stage", str(memory), *argv]
            process = subprocess.Popen(
                argv,
                env=env,
                stdout=subprocess.PIPE,
                preexec_fn=None if use_native else worker_limits,
                pass_fds=(lock.fileno(), temp_session.fileno()),
            )

            def check_resources():
                queue.poll()
                try:
                    guard_storage(database, args.reserve_gib, args.max_gib)
                    storage_plan(directory, 0, args.reserve_gib, args.max_gib)
                except StorageLimitError as error:
                    if stage != "manifest" and database.exists():
                        from smart_space_knowledge import upgrade_plan, upgrade_space_error

                        with contextlib.closing(
                            sqlite3.connect(database.as_uri() + "?mode=ro", uri=True, timeout=0.25)
                        ) as source:
                            source.execute("PRAGMA query_only=ON")
                            plan = upgrade_plan(source)
                        if plan:
                            raise upgrade_space_error(database, plan) from error
                    raise

            last_done = {}
            error = forward_stage_output(
                process, check_resources, on_done=lambda payload: last_done.update(payload)
            )
            if queue.state["cancel"]:
                queue.poll()
            if process.returncode or error:
                message = error.get("error") or "%s failed (exit %s); 已提交进度保留" % (
                    stage,
                    process.returncode,
                )
                if error.get("paused"):
                    raise InterruptedError(message)
                raise RuntimeError(message)
            process = None
            queue.finish(stage)
            state = dict(
                stage=stage,
                completed=queue.state["completed"],
                completed_at=time.strftime("%Y-%m-%dT%H:%M:%S"),
            )
            pending = catalog / "job.json.partial"
            pending.write_text(json.dumps(state))
            os.replace(pending, catalog / "job.json")
            return last_done

        def preserve_previous():
            if args.previous_db:
                previous = Path(args.previous_db).resolve()
                if previous.is_file() and previous != database:
                    with contextlib.closing(open_readonly(previous)) as old:
                        identity = manifest(old, previous)
                    stat = previous.stat()
                    row = dict(
                        identity,
                        path=str(previous),
                        bytes=stat.st_size,
                        mtime_ns=stat.st_mtime_ns,
                        read_only=True,
                        sha256=None,
                    )
                    with registry_write() as libraries:
                        if not any(r["path"] == str(previous) for r in libraries["libraries"]):
                            libraries["libraries"].append(row)

        next_stage = queue.next_stage()
        if next_stage == "retry":
            if args.ocr:
                from ocr_environment import preflight

                preflight()
            selected = document_ids(args.retry_documents_json)
            with contextlib.closing(open_readonly(database)) as source:
                if manifest(source, database).get("format") != "legacy-sqlite":
                    raise ValueError("AIKB libraries are read-only; retry on the source machine")
                slots = ",".join("?" for ident in selected)
                skipped = ignored_ids(source)
                rows = source.execute(
                    "SELECT d.id,d.path,d.root,d.name,d.category,d.size,d.modified_ms,e.status FROM documents d JOIN extraction_state e ON e.document_id=d.id WHERE d.id IN ("
                    + slots
                    + ")",
                    selected,
                ).fetchall()
                if len(rows) != len(selected) or any(
                    row[-1] not in ("failed", "missing") and row[0] not in skipped for row in rows
                ):
                    raise ValueError("Selected failures changed; refresh the list")
                items = [
                    dict(
                        path=path,
                        root=root,
                        name=name,
                        category=category,
                        size=size,
                        modifiedMs=modified,
                        isDir=False,
                    )
                    for ident, path, root, name, category, size, modified, state in rows
                ]
            retry_index = Path(temp_session.name) / "retry.json"
            retry_index.write_text(
                json.dumps(dict(items=items, generatedAt=time.strftime("%Y-%m-%dT%H:%M:%S")))
            )
            command = [
                scripts / "smart_space_knowledge.py",
                "build",
                "--index-json",
                retry_index,
                "--db",
                database,
                "--force",
                "--ocr" if args.ocr else "--no-ocr",
                "--chunk-size",
                args.chunk_size,
                "--overlap",
                args.overlap,
            ]
            for ident in selected:
                command += ["--retry-document-id", ident]
            run("retry", command)
            with contextlib.closing(open_readonly(database)) as source:
                failures = source.execute(
                    "SELECT count(*) FROM extraction_state WHERE document_id IN ("
                    + slots
                    + ") AND status IN ('failed','missing')",
                    selected,
                ).fetchone()[0]
            emit(
                done=True,
                task="pipeline",
                phase="retry-complete",
                schedulerBackend=queue.backend,
                db=str(database),
                retried=len(selected),
                retryFailures=failures,
            )
            return 0
        if next_stage == "manifest":
            run(
                "manifest",
                [
                    scripts / "smart_space_indexer.py",
                    "--roots-json",
                    args.roots_json,
                    "--exclude-roots-json",
                    json.dumps(excludes),
                    "--include-extensions-json",
                    args.include_extensions_json,
                    "--output",
                    index,
                    "--fast-full",
                    "--metadata-only",
                    "--max-items",
                    "0",
                    "--no-tags",
                    "--resume-state",
                    catalog / "manifest.resume.jsonl",
                    *(
                        [
                            "--provider-config",
                            args.provider_config,
                            "--provider-approval",
                            args.provider_approval,
                        ]
                        if args.provider_config
                        else []
                    ),
                ],
            )
        if not index_stream.exists():
            raise ValueError("请先完成第 1 步全量扫描，再执行文本建库或 OCR")
        if args.ocr_only and not database.exists():
            raise ValueError("请先完成第 1 步扫描和第 2 步文本建库，再执行 OCR")
        from smart_space_knowledge import inventory_metadata, iter_stream

        inventory = inventory_metadata(index_stream, index)
        if args.text_only or args.ocr_only:
            if {str(Path(p).resolve()) for p in inventory.get("roots", [])} != {
                str(Path(p).resolve()) for p in roots
            }:
                raise ValueError("资料目录已改变，请重新执行第 1 步全量扫描")
            paths = lambda values: {os.path.abspath(os.path.expanduser(p)) for p in values}
            extensions = lambda values: {
                p.strip().lower().lstrip(".") for p in values if p.strip().lstrip(".")
            }
            if paths(inventory.get("excludedRoots", [])) != paths(excludes) or extensions(
                inventory.get("includedExtensions", [])
            ) != extensions(json.loads(args.include_extensions_json)):
                raise ValueError("扫描范围已改变，请重新执行第 1 步全量扫描")
        if not args.ocr_only:
            has_files = any(not item["is_dir"] for total, item in iter_stream(index_stream))
            if not has_files and database.exists() and stats(database)["documents"]:
                raise RuntimeError(
                    "Empty inventory: refused to prune an existing knowledge library; use a new storage folder for an empty library"
                )
            if queue.next_stage() is None:
                emit(
                    done=True,
                    task="pipeline",
                    phase="manifest-complete",
                    schedulerBackend=queue.backend,
                    stage="manifest",
                    message="文件清单已完成，请继续第 2 步文本建库",
                )
                return 0
        if queue.next_stage() == "text":
            run(
                "text",
                [
                    scripts / "smart_space_knowledge.py",
                    "build",
                    "--index-json",
                    index,
                    "--index-stream",
                    index_stream,
                    "--db",
                    database,
                    "--no-ocr",
                    "--chunk-size",
                    args.chunk_size,
                    "--overlap",
                    args.overlap,
                ],
            )
        preserve_previous()
        if not args.ocr_only:
            emit(task="pipeline", stage="text", phase="ready", db=str(database))
        cloud_ocr_summary = None
        if queue.next_stage() == "cloud-ocr":
            cfg_path = Path(args.cloud_ocr_config).expanduser()
            cloud_cfg = {}
            if cfg_path.is_file() and not cfg_path.is_symlink():
                try:
                    cloud_cfg = json.loads(cfg_path.read_text(encoding="utf-8"))
                except (OSError, ValueError, UnicodeError):
                    pass
            if (
                isinstance(cloud_cfg, dict)
                and cloud_cfg.get("enabled")
                and str(cloud_cfg.get("api_key", "")).strip()
            ):
                cloud_ocr_summary = run(
                    "cloud-ocr",
                    [
                        scripts / "cloud_ocr_alibaba.py",
                        "--db",
                        database,
                        "--cache-dir",
                        directory / "ocr-cache",
                        "--usage-log",
                        directory / "cloud-ocr-usage.jsonl",
                        "--config",
                        cfg_path,
                        "--ocr-languages",
                        args.ocr_languages,
                        "--jsonl",
                    ],
                )
                if cloud_cfg.get("cache_only_local", True):
                    env["AI_SPACE_OCR_CACHE_ONLY"] = "1"
            else:
                # Never mark a disabled cloud stage as completed.
                queue.state["cloud"] = False
        if queue.next_stage() == "ocr":
            if env.get("AI_SPACE_OCR_CACHE_ONLY") != "1":
                from ocr_environment import preflight

                preflight()
            if not database.exists():
                raise ValueError("Run manifest and text stages before OCR")
            run(
                "ocr",
                [
                    scripts / "smart_space_knowledge.py",
                    "build",
                    "--index-json",
                    index,
                    "--index-stream",
                    index_stream,
                    "--db",
                    database,
                    "--ocr",
                    "--ocr-only",
                    "--chunk-size",
                    args.chunk_size,
                    "--overlap",
                    args.overlap,
                ],
            )
        if queue.next_stage() is not None:
            raise RuntimeError("建库任务未完成")
        summary = stats(database)
        extra_fields = {"cloudOcr": cloud_ocr_summary} if cloud_ocr_summary else {}
        emit(
            done=True,
            task="pipeline",
            phase="complete",
            schedulerBackend=queue.backend,
            ocr=args.ocr or args.ocr_only,
            db=str(database),
            documents=summary["documents"],
            extractionStates=summary["extractionStates"],
            **extra_fields,
        )
        return 0
    except Exception as exc:
        message = (
            "另一个建库任务正在使用该目录，请先暂停或等待完成"
            if isinstance(exc, BlockingIOError)
            else str(exc) or type(exc).__name__
        )
        emit(
            done=True,
            task="pipeline",
            error=message,
            errorType=type(exc).__name__,
            paused=isinstance(exc, InterruptedError),
            schedulerBackend=queue.backend,
        )
        return 1
    finally:
        if process and process.poll() is None:
            # Qt starts a private session. Include parser grandchildren when
            # memory pressure or a direct signal stops just the supervisor.
            if os.getsid(0) == os.getpid():
                os.killpg(os.getpid(), signal.SIGTERM)
                os.killpg(os.getpid(), signal.SIGCONT)
            else:
                process.terminate()
                with contextlib.suppress(ProcessLookupError):
                    process.send_signal(signal.SIGCONT)
            try:
                process.wait(timeout=3)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()
        if temp_session:
            temp_session.cleanup()
        for sig, handler in previous_handlers.items():
            signal.signal(sig, handler)


if __name__ == "__main__":
    sys.exit(main())
