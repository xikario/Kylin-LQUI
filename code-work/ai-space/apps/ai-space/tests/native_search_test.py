"""Exercise the installed Rust query path. A silent Python fallback must fail parity tests."""
import contextlib
import hashlib
import io
import os
from pathlib import Path
import sqlite3
import sys
import tempfile
from unittest.mock import patch

sys.path.insert(0, sys.argv[1])
import knowledge_library as library
import native_worker as worker
import smart_space_knowledge as knowledge


def fixture(path):
    db = knowledge.open_db(path)
    docs = [
        ("部署计划 ABC.txt", ["项目说明。部署计划 ABC", "部署计划 ABC"]),
        ("验收报告.md", ["部署计划\nABC", "甲乙，乙丙，丙丁", "甲乙"]),
        ("ABC 元数据.txt", []),
        ("旧版参考.txt", ["甲乙", "甲乙  乙丙", "ABC 系统文档"]),
        ("kylin-LQUI.txt", ["Straße Python_3 Kylin-LQUI", "数据测试" * 1500 + "独特检索"]),
    ]
    for ident, (title, chunks) in enumerate(docs, 1):
        db.execute(
            "INSERT INTO documents(id,path,name,category,content_hash) VALUES(?,?,?,?,?)",
            (ident, "/fixture/" + title, title, "documents", str(ident)),
        )
        db.execute(
            "INSERT INTO document_names_fts(rowid,name,document_id) VALUES(?,?,?)",
            (ident, " ".join(c for c in title.casefold() if c.isalnum()), ident),
        )
        db.execute(
            "INSERT INTO document_availability(document_id,status) VALUES(?,?)",
            (ident, "present" if ident != 4 else "unseen"),
        )
        db.execute(
            "INSERT INTO extraction_state(document_id,status) VALUES(?,?)", (ident, "partial")
        )
        for n, text in enumerate(chunks):
            chunk = db.execute(
                "INSERT INTO chunks(document_id,ordinal,content) VALUES(?,?,?)", (ident, n, text)
            ).lastrowid
            db.execute(
                "INSERT INTO chunks_fts(rowid,content,document_id,chunk_id) VALUES(?,?,?,?)",
                (chunk, knowledge.fts_text(text), ident, chunk),
            )
    # Corrupt metadata in a candidate must never cause a cross-document citation.
    db.execute("INSERT INTO chunks_fts(content,document_id,chunk_id) VALUES('mismatch',5,1)")
    db.commit()
    db.close()


def search(path, query, limit=20, body=False):
    result = library.search_one(path, query, limit, 4000, body)
    result.pop("elapsed_ms", None)
    assert not result["timed_out"]
    return result


def compare(path):
    digest = hashlib.sha256(path.read_bytes()).digest()
    for text in [
        "ABC",
        "部署计划",
        "验收报告",
        "甲乙丙丁",
        "abc 未出现",
        "Kylin-LQUI",
        "独特检索",
        "Python_3",
        "mismatch",
        "不存在",
        "ABC 元数据",
        "abc.",
    ]:
        for limit, body in ((1, False), (20, False), (20, True)):
            with patch.dict(os.environ, AI_SPACE_BACKEND="python"):
                expected = search(path, text, limit, body)
            with patch.object(
                library, "open_readonly", side_effect=AssertionError("second connection")
            ), patch.object(
                library, "_filename_rows", side_effect=AssertionError("title fallback")
            ), patch.object(
                library, "_body_rows", side_effect=AssertionError("body fallback")
            ):
                actual = search(path, text, limit, body)
            assert actual == expected, (text, limit, body)
    hits = search(path, "甲乙丙丁")["results"]
    assert {hit["document_id"] for hit in hits} == {2, 4} and all(h["relaxed"] for h in hits)
    assert not search(path, "mismatch")["results"]
    assert hashlib.sha256(path.read_bytes()).digest() == digest


with tempfile.TemporaryDirectory() as temporary:
    root = Path(temporary)
    path = root / "本地 #1 ? 资料.sqlite"
    fixture(path)
    compare(path)
    package = root / "快照.aikb"
    with contextlib.redirect_stdout(io.StringIO()):
        library.export_library(path, package, "验收库", 0.01, 1)
    compare(package)
    with contextlib.closing(sqlite3.connect(path)) as db:
        db.executescript("DROP TABLE document_names_fts; DROP TABLE document_availability;")
    compare(path)
    args = dict(path=str(path), query="ABC", limit=10, budget_ms=1000, body_only=False)
    missing = root / "absent.sqlite"
    assert worker.request("search", dict(args, path=str(missing))) is None and not missing.exists()
    for bad in (dict(limit=201), dict(budget_ms=0), dict(query="a" * 1001)):
        assert worker.request("search", dict(args, **bad)) is None
    expected = search(path, "ABC")
    with patch.object(worker, "request", return_value={"titles": [[]]}):
        assert search(path, "ABC") == expected
    with patch.object(worker, "request", side_effect=AssertionError("short budget")):
        assert library.search_one(path, "ABC", budget_ms=100)["results"]
    with worker._lock:
        assert search(path, "ABC") == expected
    # Query while a writer has uncommitted WAL changes. Only the committed
    # snapshot may be used, and no statement may leak into the next request.
    with contextlib.closing(sqlite3.connect(path)) as db:
        db.execute("UPDATE documents SET name='pending' WHERE id=1")
        assert search(path, "ABC") == expected
        db.rollback()
    with contextlib.closing(sqlite3.connect(path)) as db:
        db.execute("UPDATE meta SET value='99' WHERE key='schema_version'")
        db.commit()
        assert worker.request("search", args) is None
        db.execute("UPDATE meta SET value='2' WHERE key='schema_version'")
        db.commit()
    worker._process.kill()
    worker._process.wait()
    assert search(path, "ABC") == expected and worker._failed
print("PASS 108 ranked queries, AIKB, legacy tables, invalid inputs and worker exit")
