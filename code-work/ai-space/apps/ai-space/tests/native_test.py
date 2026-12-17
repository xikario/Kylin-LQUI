"""Parity for the installed Python/Rust pipeline using only synthetic data."""
import hashlib
import os
from pathlib import Path
import random
import sqlite3
import sys
import tempfile

sys.path.insert(0, sys.argv[1])
import native_worker as worker
import smart_space_knowledge as kb
import smart_space_indexer as indexer
import knowledge_library as query

assert worker.request("ping") == 1
randomizer = random.Random(8132)
alphabet = "应用空间XYZ123. -_\t\n\r\x00\x1d\x0b\u3000\u9fff\u3400\ua000🗂️ßéதமிழ்ภาษา。！？ん한글"
rows = ["".join(randomizer.choices(alphabet, k=i % 198)) for i in range(2005)]
for i in range(0, len(rows), 100):
    batch = rows[i : i + 100]
    assert worker.request("fts", batch) == [kb.fts_text(s) for s in batch]
for text in rows[:300]:
    segments = query.SEGMENT.findall(text)[:12]
    phrases = [" ".join(query.TOKEN.findall(s.casefold())) for s in segments]
    assert worker.request("query", text) == [segments, list(filter(bool, phrases))]
for text in ["\n" * 8000, "abc. " * 3100, "  \0" + "。".join(rows[:225]), "无换行" * 5000]:
    item = {"content": text, "modified_ms": 100, "size": len(text)}

    def results():
        return (
            kb.split_chunks(text, 421, 600),
            kb.content_signature(item),
            indexer.compact_text(text, 65535),
        )

    native = results()
    os.environ["AI_SPACE_BACKEND"] = "python"
    assert native == results()
    del os.environ["AI_SPACE_BACKEND"]
with tempfile.TemporaryDirectory() as d:
    folder = Path(d)
    (folder / "子目录").mkdir()
    (folder / ".hidden").touch()
    (folder / "普通文件").write_text("测试")
    assert sorted((e.name, e.is_dir(follow_symlinks=False)) for e in worker.entries(d)) == [
        ("子目录", True),
        ("普通文件", False),
    ]
    (folder / "别名").symlink_to(folder / "子目录")
    assert worker.request("scan", d) is None
    assert any(e.is_symlink() for e in worker.entries(d))
chunks = [(str(i), "[文档: 样本 | 段落]\n" + text) for i, text in enumerate(rows)]


def build():
    db = sqlite3.connect(":memory:")
    db.execute("CREATE VIRTUAL TABLE docs USING fts5(name,path,body)")
    db.executemany(
        "INSERT INTO docs VALUES(?,?,?)", (r[2:] for r in kb.indexed_chunks(chunks, "样本", "目录"))
    )
    result = [
        db.execute(
            "SELECT rowid,rank FROM docs WHERE docs MATCH ? ORDER BY rank,rowid", (q,)
        ).fetchall()
        for q in ("空", "应", "用", "间", "空 AND 间", '"应 用"', "abc", "XYZ", "1", "样", "目", "不存在")
    ]
    db.close()
    return result


native = build()
assert not worker._failed
worker._process.kill()
worker._process.wait()
assert native == build() and worker._failed
print("PASS parity, scan policy, FTS5 ranks, worker death fallback")
