"""End-to-end tests against disposable personal libraries, never the user database."""
import contextlib
import io
import json
import os
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile
from unittest.mock import patch

runtime = Path(sys.argv[1]).resolve()
sys.path.insert(0, str(runtime))
import knowledge_library as library
import knowledge_maintenance as maintenance
import knowledge_writer as writer
import smart_space_knowledge as knowledge


def build(db, backend, *args):
    output = subprocess.check_output(
        [
            sys.executable,
            "-B",
            str(runtime / "smart_space_knowledge.py"),
            "build",
            "--no-ocr",
            "--db",
            str(db),
            "--index-json",
            str(index),
            *args,
        ],
        env=dict(os.environ, AI_SPACE_BACKEND=backend),
        text=True,
        timeout=45,
    )
    report = json.loads(output.splitlines()[-1])
    assert report["done"] and report["writeBackend"] == backend, report
    return report


def snapshot(path):
    with contextlib.closing(sqlite3.connect(path)) as db:
        assert db.execute("PRAGMA integrity_check").fetchone() == ("ok",)
        assert not db.execute("PRAGMA foreign_key_check").fetchall()
        for table in ("chunks_fts", "document_names_fts"):
            db.execute(f"INSERT INTO {table}({table}) VALUES('integrity-check')")
        return [
            db.execute("SELECT " + sql).fetchall()
            for sql in (
                "* FROM documents ORDER BY id",
                "* FROM chunks ORDER BY id",
                "rowid,* FROM chunks_fts ORDER BY rowid",
                "rowid,* FROM document_names_fts ORDER BY rowid",
                "document_id,status FROM document_availability ORDER BY document_id",
                "document_id,source_signature,parser_version,status,issues_json,source_kind,indexed_chars,"
                "extracted_blocks,failure_category FROM extraction_state ORDER BY document_id",
                "* FROM extraction_summary ORDER BY document_id",
                "* FROM seen_paths",
            )
        ]


def parity(*args):
    results = [
        build(path, backend, *args) for path, backend in ((native, "rust"), (legacy, "python"))
    ]
    for key in ("documents", "chunks", "updated", "reused", "deleted", "extractionStates"):
        assert results[0][key] == results[1][key], key
    assert snapshot(native) == snapshot(legacy)
    return results[0]


def manifest(rows):
    index.write_text(json.dumps(dict(items=rows), ensure_ascii=False))


def assert_raises(error, function, *args):
    try:
        function(*args)
    except error:
        return
    raise AssertionError("Expected " + error.__name__)


with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    os.environ.update(
        XDG_CONFIG_HOME=str(root / "config"),
        XDG_DATA_HOME=str(root / "data"),
        AI_SPACE_BACKEND="rust",
    )
    native, legacy, index = root / "本地 #1.sqlite", root / "legacy.sqlite", root / "index.json"
    rows = []
    for n in range(54):
        original = root / f"笔记{n}.txt"
        original.write_text(("保留原文 Ab_C 方案。\n" * (17000 if n == 0 else 3)) + str(n))
        rows.append(
            dict(
                path=str(original),
                root=str(root),
                name=original.name,
                category="documents",
                isDir=False,
                content="",
            )
        )
    manifest(rows)
    first = parity()
    assert first["extractionBackends"] == {"rust": 54}, first
    assert (
        first["updated"] == 54
        and first["chunks"] > 182
        and first["indexMaintenance"]["status"] == "optimized"
    )
    assert parity()["reused"] == 54
    saved = library.search_one(native, "保留原文", 100, 5000, True)["results"]
    ref = next(r["reference"] for r in saved if r["document_id"] == 1)
    Path(rows[2]["path"]).write_text("更新内容，新版本。")
    assert parity()["updated"] == 1
    assert ref in [
        r["reference"] for r in library.search_one(native, "保留原文", 100, 5000, True)["results"]
    ]
    assert parity("--retry-document-id", "3")["indexMaintenance"]["status"] == "deferred"
    assert parity()["indexMaintenance"]["status"] == "optimized"
    print(
        "PASS initial build, multi-batch chunks, exact index parity, incremental, retry, references"
    )

    before = snapshot(native)
    db = knowledge.open_db(native)
    write = writer.load(db)
    assert write
    assert_raises(sqlite3.Error, db.execute, "SELECT load_extension('disabled')")
    # A transaction must never expose half a replacement to a concurrent reader.
    write(
        "document",
        [1, rows[0]["path"], str(root), rows[0]["name"], "documents", "txt", 0, 0, "test"],
    )
    write("replace_body", 1)
    write("chunks", [1, 0, "x", "x", [["a", "uncommitted"]]])
    with contextlib.closing(library.open_readonly(native)) as reader:
        assert (
            reader.execute(
                "SELECT content FROM chunks WHERE document_id=1 ORDER BY ordinal"
            ).fetchone()[0]
            == before[1][0][-1]
        )
        assert_raises(ValueError, writer.load, reader)
    assert_raises(sqlite3.Error, write, "chunks", [1, 0, "x", "x", [["a", "duplicate ordinal"]]])
    write("restore")
    assert db.execute("SELECT * FROM chunks ORDER BY id").fetchall() == before[1]
    write("rollback")
    db.close()
    assert snapshot(native) == before
    # Exit a disposable writer without cleanup after deleting FTS + raw data.
    interrupted = """import os,sys
sys.path.insert(0,sys.argv[1])
import smart_space_knowledge as k, knowledge_writer as w
db=k.open_db(sys.argv[2]); write=w.load(db);assert write
write('remove',[1,2,3]);os._exit(42)"""
    assert (
        subprocess.run(
            [sys.executable, "-B", "-c", interrupted, str(runtime), str(native)], timeout=15
        ).returncode
        == 42
    )
    assert snapshot(native) == before
    print(
        "PASS isolation, disabled extension loading, read-only rejection, failed batch rollback, crash recovery"
    )

    manifest(rows[:-3])
    assert parity()["deleted"] == 0
    for path in (native, legacy):
        with contextlib.closing(sqlite3.connect(path)) as db:
            db.execute(
                "UPDATE document_availability SET absent_since='2000-01-01T00:00:00Z' WHERE status='unseen'"
            )
            db.commit()
    Path(rows[-1]["path"]).unlink()
    Path(rows[-2]["path"]).unlink()
    preview = maintenance.prune_absent(native, 30)
    assert preview["count"] == 3
    args = (native, 30, preview["cutoff"], preview["selection_token"], True, 0.01)
    before = snapshot(native)
    with contextlib.redirect_stdout(io.StringIO()):
        with patch.object(maintenance, "guard_storage", side_effect=[None, InterruptedError()]):
            assert_raises(InterruptedError, maintenance.prune_absent, *args)
        assert snapshot(native) == before
        result = maintenance.prune_absent(*args)
        assert (
            result["writeBackend"] == "rust" and result["deleted"] == 2 and result["restored"] == 1
        )
        assert_raises(ValueError, maintenance.prune_absent, *args)
    assert Path(rows[-3]["path"]).is_file()
    assert len(snapshot(native)[0]) == 52
    assert build(native, "rust", "--prune-unseen")["deleted"] == 1
    assert Path(rows[-3]["path"]).is_file()
    assert len(snapshot(native)[0]) == 51
    print(
        "PASS retention, preview token, cancellation, reappearing sources, explicit pruning, FTS integrity"
    )

    with contextlib.closing(knowledge.open_db(root / "fragment.sqlite")) as db:
        write = writer.load(db)
        assert write
        with patch.object(writer, "EXTENSION", root / "missing.so"):
            assert writer.load(db) is None
        db.execute("PRAGMA application_id=0x41494B42")
        assert_raises(ValueError, writer.load, db)
        db.execute("PRAGMA application_id=0")
        db.execute("INSERT INTO documents(id,path,name) VALUES(1,'a','a')")
        db.execute("INSERT INTO chunks(id,document_id,ordinal,content) VALUES(1,1,0,'text')")
        for i in range(15):
            db.execute("DELETE FROM chunks_fts WHERE rowid=1")
            db.execute(
                "INSERT INTO chunks_fts(rowid,document_id,chunk_id,content) VALUES(1,1,1,'text')"
            )
            db.commit()
        db.execute(
            "INSERT INTO chunks_fts(rowid,document_id,chunk_id,content) VALUES(2,2,2,'ghost')"
        )
        db.commit()
        assert write("orphans") == 1
        write("commit")
        with contextlib.redirect_stdout(io.StringIO()):
            with patch.dict(os.environ, AI_SPACE_STORAGE_DIRECTORY=str(root)), patch.object(
                library, "guard_storage", side_effect=library.StorageLimitError("quota")
            ):
                status = knowledge.optimize_fts(db, str(root / "fragment.sqlite"), True, write)
                assert status["status"] == "skipped" and "quota" in status["reason"]
            assert db.execute("SELECT content FROM chunks").fetchall() == [("text",)]
            status = knowledge.optimize_fts(db, str(root / "fragment.sqlite"), False, write)
            assert status["status"] == "optimized" and status["steps"] > 1
        db.execute("INSERT INTO chunks_fts(chunks_fts) VALUES('integrity-check')")
    print(
        "PASS fragmented FTS merge, quota retry, orphan cleanup, AIKB refusal, missing extension fallback"
    )
