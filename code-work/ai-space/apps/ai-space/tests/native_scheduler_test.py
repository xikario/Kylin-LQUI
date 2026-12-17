"""Exercise the installed pipeline and its Rust decisions in a disposable library."""
import contextlib
import itertools
import json
import os
from pathlib import Path
import signal
import sqlite3
import subprocess
import sys
import tempfile
from unittest.mock import patch

runtime = Path(sys.argv[1]).resolve()
sys.path.insert(0, str(runtime))
import job_scheduler
import knowledge_writer
import native_worker
import smart_space_indexer as indexer
import smart_space_knowledge as knowledge


def decisions(root):
    for mode, ocr, cloud in itertools.product(
        ("full", "manifest", "text", "ocr", "retry"), (False, True), (False, True)
    ):
        state = dict(
            mode=mode,
            ocr=ocr,
            cloud=cloud,
            completed=[],
            active=None,
            cancel=False,
            threads=4,
            cpus=3,
            available=4096,
            memory=9000,
        )
        while True:
            result = native_worker.request("schedule", state)
            assert result == job_scheduler.fallback(state) and result["threads"] == 3, result
            if result["action"] == "done":
                break
            stage = result["pending"][0]
            assert result["action"] == "start"
            state["active"] = stage
            assert native_worker.request("schedule", state)["action"] == "wait"
            state["completed"].append(stage)
            state["active"] = None
    state.update(mode="full", completed=[], memory=0, available=384, cloud=False)
    for active, free, expected in (
        (None, 384, "start"),
        (None, 383, "pressure"),
        ("manifest", 256, "wait"),
        ("manifest", 255, "pressure"),
    ):
        state.update(active=active, available=free)
        result = native_worker.request("schedule", state)
        assert result == job_scheduler.fallback(state)
        assert (result["action"], result["memory"], result["threads"]) == (expected, 512, 1)
    assert native_worker.request("schedule", dict(state, cancel=True))["action"] == "cancel"
    assert native_worker.request("schedule", dict(state, completed=["text"])) is None
    with contextlib.closing(knowledge.open_db(str(root / "decisions.sqlite"))) as db:
        write = knowledge_writer.load(db)
        assert write
        for status, prior, force, media, ocr, only in itertools.product(
            ("complete", "partial", "no_text", "failed", "missing"),
            ("new", "alt", "old"),
            (True, False),
            (True, False),
            (True, False),
            (True, False),
        ):
            args = ((prior, status), "new", "alt", force, media, ocr, only)
            assert knowledge_writer.reuse(write, *args) == knowledge_writer.reuse(None, *args)
        write("clear_seen")
        assert not write("checkpoint", [4999, 49, False]) and db.in_transaction
        for event in ([5000, 49, False], [20, 50, False], [0, 1, True]):
            write("clear_seen")
            assert write("checkpoint", event) and not db.in_transaction
    print(
        "PASS queue order, admission, cancellation, memory, thread limits, reuse and commit boundaries"
    )


def journal(root):
    path = root / "resume.jsonl"
    signature = {"roots": ["中文"], "mode": "full"}
    assert native_worker.request("recover", ["bad", '{"kind":"entry","item":{"path":"x"}}']) == [
        {"path": "x"}
    ]

    def load():
        return indexer.ResumeJournal(path, signature)

    log = load()
    for n in range(610):
        log.record({"path": str(n % 503), "name": str(n)})
    log.close()
    with path.open("ab") as out:
        out.write(b'{"kind":"entry","item":{"path":"\xe4\xb8')
    with patch.object(native_worker, "request", wraps=native_worker.request) as request:
        log = load()
        assert len(log.entries) == 503 and log.entries["0"]["name"] == "503"
        assert request.call_count == 3
    log.record({"path": "下一条"})
    log.close()
    log = load()
    assert "下一条" in log.entries
    log.close()
    log = indexer.ResumeJournal(path, dict(signature, roots=["其他"]))
    assert not log.entries
    log.close(completed=True)
    print("PASS parallel journal recovery, torn UTF-8, append, duplicate ordering, changed scope")


def pipeline(root):
    source = root / "source"
    source.mkdir()
    library = root / "library"
    db = library / "smart-space-knowledge.sqlite"
    for n in range(526):
        (source / f"{n:04}.txt").write_text("正文版本甲")
    command = [
        sys.executable,
        "-B",
        str(runtime / "knowledge_jobs.py"),
        "--directory",
        str(library),
        "--roots-json",
        json.dumps([str(source)]),
        "--reserve-gib",
        ".01",
        "--ocr-memory",
        "512",
    ]

    def execute(*extra, backend="rust", success=True, cmd=command):
        proc = subprocess.run(
            cmd + list(extra),
            capture_output=True,
            text=True,
            timeout=45,
            env=dict(os.environ, AI_SPACE_BACKEND=backend),
        )
        events = [json.loads(line) for line in proc.stdout.splitlines()]
        assert events and events[-1]["done"] and (proc.returncode == 0) == success, (
            events[-2:],
            proc.stderr,
        )
        return events

    def inject(code):
        script = (
            "import sys;sys.path.insert(0,sys.argv[1]);sys.argv=sys.argv[2:];"
            "import job_scheduler as j, knowledge_jobs as jobs\n"
            + code
            + "\nraise SystemExit(jobs.main())"
        )
        return [sys.executable, "-c", script, str(runtime), *command[2:]]

    low = execute(success=False, cmd=inject("j.ocr_budget.available_memory=lambda:383*1024**2"))
    assert low[-1]["paused"] and low[-1]["schedulerBackend"] == "rust" and not db.exists()
    assert not any(e.get("phase") == "start" for e in low)
    stop = execute(
        success=False,
        cmd=inject(
            """
finish=j.StageQueue.finish
def pause(self,stage):
    finish(self,stage)
    self.cancel()
j.StageQueue.finish=pause"""
        ),
    )
    assert stop[-1]["paused"] and not db.exists()
    assert [e["stage"] for e in stop if e.get("phase") == "start"] == ["manifest"]
    print("PASS low-memory refusal and between-stage cancellation")
    # Leave the real builder suspended just after a durable checkpoint. The
    # supervisor must notice cancellation even when no new JSON arrives.
    interrupted = inject(
        '''import os
original = jobs.subprocess.Popen
def child(cmd, **kw):
    prefix, cmd = (cmd[:3], cmd[3:]) if cmd[1:2]==['--stage'] else ([],cmd)
    if len(cmd)>1 and str(cmd[1]).endswith('smart_space_knowledge.py'):
        cmd = [cmd[0], '-c', """import sys,os,signal
sys.path.insert(0,sys.argv[1]);sys.argv=sys.argv[2:]
import smart_space_knowledge as k
emit=k.emit
def pause(**row):
    if row.get('phase')=='build' and row['processed']>=50:
        emit(task='test',pid=os.getpid())
        os.kill(os.getpid(),signal.SIGSTOP)
    emit(**row)
k.emit=pause
raise SystemExit(k.main())""", os.path.dirname(cmd[1]), *cmd[1:]]
    return original(prefix+cmd, **kw)
jobs.subprocess.Popen=child'''
    )
    with subprocess.Popen(
        interrupted,
        start_new_session=True,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
    ) as proc:
        try:
            for line in proc.stdout:
                event = json.loads(line)
                if event.get("task") == "test":
                    pid = event["pid"]
                    break
            else:
                raise AssertionError((event, proc.stderr.read()))
            assert "另一个" in execute(success=False)[-1]["error"]
            proc.send_signal(signal.SIGTERM)
            out, err = proc.communicate(timeout=7)
            final = json.loads(out.splitlines()[-1])
            assert final["paused"] and final["schedulerBackend"] == "rust" and proc.returncode, (
                final,
                err,
            )
            assert not Path(f"/proc/{pid}").exists()
        finally:
            if proc.poll() is None:
                os.killpg(proc.pid, signal.SIGKILL)
    with contextlib.closing(sqlite3.connect(str(db))) as conn:
        saved = conn.execute("SELECT path FROM documents").fetchall()
    assert 0 < len(saved) < 526
    target = Path(saved[0][0])
    old = target.stat()
    replacement = root / "replacement"
    replacement.write_text("正文版本乙")
    os.utime(replacement, ns=(old.st_atime_ns, old.st_mtime_ns))
    replacement.replace(target)
    events = execute()
    starts = [e for e in events if e.get("phase") == "start"]
    assert [e["stage"] for e in starts] == ["manifest", "text"]
    assert all(
        e["schedulerBackend"] == "rust" and e["memoryMiB"] == 512 and e["rustThreads"] <= 2
        for e in starts
    )
    build = next(e for e in events if e.get("task") == "build" and e.get("done"))
    assert (
        build["writeBackend"] == "rust"
        and build["reused"] == len(saved) - 1
        and build["documents"] == 526
    ), build
    with contextlib.closing(sqlite3.connect(str(db))) as conn:
        assert conn.execute(
            "SELECT count(*) FROM chunks WHERE content LIKE '%正文版本乙%'"
        ).fetchone() == (1,)
        assert conn.execute("PRAGMA integrity_check").fetchone() == ("ok",)
        assert conn.execute(
            "SELECT count(*) FROM document_availability WHERE status='present'"
        ).fetchone() == (526,)
    recovered = execute(
        cmd=inject(
            """
finish=j.StageQueue.finish
def crash(self,stage):
    finish(self,stage)
    if stage=='manifest':
        j.native_worker._process.kill()
        j.native_worker._process.wait()
j.StageQueue.finish=crash"""
        )
    )
    starts = [(e["stage"], e["schedulerBackend"]) for e in recovered if e.get("phase") == "start"]
    assert starts == [("manifest", "rust"), ("text", "python")], starts
    print("PASS scheduler exit continues from the successful prefix without replay")
    assert execute("--text-only", backend="python")[-1]["schedulerBackend"] == "python"
    assert (
        "范围"
        in execute("--text-only", "--include-extensions-json", '["txt"]', success=False)[-1][
            "error"
        ]
    )
    print(
        "PASS stopped child cancellation, competing pipeline, committed resume, replacement, 526 files, fallback"
    )


with tempfile.TemporaryDirectory() as tmp:
    os.environ.update(
        HOME=tmp,
        AI_SPACE_BACKEND="rust",
        PYTHONDONTWRITEBYTECODE="1",
        XDG_CONFIG_HOME=tmp + "/config",
        XDG_DATA_HOME=tmp + "/data",
    )
    root = Path(tmp)
    decisions(root)
    journal(root)
    pipeline(root)
