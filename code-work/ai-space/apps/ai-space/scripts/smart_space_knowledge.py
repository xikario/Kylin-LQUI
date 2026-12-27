#!/usr/bin/env python3
"""Low-resource local knowledge base worker for UKUI Fences Smart Space.

The worker deliberately stays outside the GUI process. The index snapshot is
a file manifest; document bodies are read from originals and streamed into a
resumable SQLite/FTS5 database for
local retrieval. It never calls a remote model or sends indexed content over
the network. Every command prints one compact JSON object per line so the Qt
client and Agent Skills can consume the same protocol.
"""

import argparse
import contextlib
import fcntl
import gzip
import hashlib
import json
import os
import re
import sqlite3
import stat
import struct
import sys
import threading
import time
import uuid
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import native_worker
import knowledge_writer
from smart_space_extract import (
    Extraction,
    EXTRACTOR_VERSION,
    SUPPORTED_SUFFIXES,
    IMAGE_SUFFIXES,
    parser_version,
)

SCHEMA_VERSION = "2"
HAN_RE = re.compile(r"[\u3400-\u9fff]")
WORD_RE = re.compile(r"[0-9A-Za-z_]+|[\u3400-\u9fff]")
MAX_LEGACY_JSON_BYTES = 64 * 1024 * 1024
MAX_SEARCH_LIMIT = 1000
MAX_SEARCH_ROWS = 6000
FTS_BM25_WEIGHTS = (8.0, 3.0, 1.0)
SCORE_MIN = 65
SCORE_SPAN = 30
RELAXED_SCORE_MIN = 50
RELAXED_SCORE_SPAN = 36
RELAXED_QUERY_STOP_TOKENS = frozenset(
    "请帮我查找搜索一下有关相关资料文件内容给出列出显示所有" "这个那个哪些什么是否怎么如何的了和与或及中里内上下面" "关于按照根据"
)
EMIT_LOCK = threading.Lock()


def emit(**values):
    # Keep the JSON-lines protocol atomic for GUI and Agent Skill callers.
    with EMIT_LOCK:
        print(json.dumps(values, ensure_ascii=False, separators=(",", ":")), flush=True)


def secure_db_files(path):
    for suffix in ("", "-wal", "-shm"):
        candidate = path + suffix
        try:
            if os.path.exists(candidate):
                os.chmod(candidate, 0o600)
        except OSError:
            # Permission hardening is best-effort on non-POSIX/network
            # filesystems. SQLite will still enforce its normal access rules.
            pass


def validate_schema(db, allow_missing):
    has_meta = db.execute(
        "SELECT 1 FROM sqlite_master WHERE type='table' AND name='meta'"
    ).fetchone()
    if not has_meta:
        if allow_missing:
            return
        raise RuntimeError("knowledge database schema is missing")
    existing = db.execute("SELECT value FROM meta WHERE key='schema_version'").fetchone()
    if not existing:
        if allow_missing:
            return
        raise RuntimeError("knowledge database schema version is missing")
    if existing[0] != SCHEMA_VERSION:
        raise RuntimeError(
            "unsupported knowledge schema version %s (expected %s)" % (existing[0], SCHEMA_VERSION)
        )


def migrate_legacy_schema(db):
    """Drop obsolete derived columns while preserving raw chunks."""
    version = db.execute("SELECT value FROM meta WHERE key='schema_version'").fetchone()
    if not version or version[0] != "1":
        return
    db.commit()
    db.execute("PRAGMA foreign_keys=OFF")
    db.execute("BEGIN")
    try:
        db.execute(
            """CREATE TABLE documents_clean (
                id INTEGER PRIMARY KEY,
                path TEXT NOT NULL UNIQUE,
                root TEXT NOT NULL DEFAULT '',
                name TEXT NOT NULL DEFAULT '',
                category TEXT NOT NULL DEFAULT '',
                suffix TEXT NOT NULL DEFAULT '',
                modified_ms INTEGER NOT NULL DEFAULT 0,
                size INTEGER NOT NULL DEFAULT 0,
                content_hash TEXT NOT NULL DEFAULT ''
            )"""
        )
        db.execute(
            """INSERT INTO documents_clean(
                id,path,root,name,category,suffix,modified_ms,size,content_hash)
                SELECT id,path,root,name,category,suffix,modified_ms,size,
                       content_hash
                  FROM documents"""
        )
        db.execute(
            """CREATE TABLE chunks_clean (
                id INTEGER PRIMARY KEY,
                document_id INTEGER NOT NULL REFERENCES documents_clean(id)
                    ON DELETE CASCADE,
                ordinal INTEGER NOT NULL,
                locator TEXT NOT NULL DEFAULT '',
                content TEXT NOT NULL,
                UNIQUE(document_id, ordinal)
            )"""
        )
        db.execute(
            """INSERT INTO chunks_clean(id,document_id,ordinal,locator,content)
                SELECT id,document_id,ordinal,locator,content FROM chunks"""
        )
        db.execute("DROP TABLE IF EXISTS chunks_fts")
        db.execute("DROP TABLE chunks")
        db.execute("DROP TABLE documents")
        db.execute("ALTER TABLE documents_clean RENAME TO documents")
        db.execute("ALTER TABLE chunks_clean RENAME TO chunks")
        db.execute("CREATE INDEX chunks_document_idx ON chunks(document_id)")
        db.execute(
            """CREATE VIRTUAL TABLE chunks_fts USING fts5(
                name, path, content,
                locator UNINDEXED, document_id UNINDEXED, chunk_id UNINDEXED,
                tokenize='unicode61 remove_diacritics 2')"""
        )
        for row in db.execute(
            """SELECT c.id,d.id,d.name,d.path,c.content,c.locator
                     FROM chunks c JOIN documents d ON d.id=c.document_id
                    ORDER BY c.id"""
        ):
            chunk_id, doc_id, name, path, content, locator = row
            db.execute(
                """INSERT INTO chunks_fts(
                    name,path,content,locator,document_id,chunk_id)
                    VALUES(?,?,?,?,?,?)""",
                (fts_text(name), fts_text(path), fts_text(content), locator, doc_id, chunk_id),
            )
        db.execute(
            "INSERT OR REPLACE INTO meta(key,value) VALUES('schema_version',?)", (SCHEMA_VERSION,)
        )
        db.commit()
    except Exception:
        db.rollback()
        raise
    finally:
        db.execute("PRAGMA foreign_keys=ON")


def upgrade_plan(db):
    tables = {row[0] for row in db.execute("SELECT name FROM sqlite_master WHERE type='table'")}
    if "documents" not in tables or not db.execute("SELECT 1 FROM documents LIMIT 1").fetchone():
        return []
    meta = dict(db.execute("SELECT key,value FROM meta")) if "meta" in tables else {}
    stages = []
    if meta.get("schema_version") == "1":
        stages.append("旧正文结构")
    if "document_names_fts" not in tables:
        stages.append("文件名索引")
    if meta.get("fts_rowid_layout") != "chunk-id-v1":
        stages.append("正文索引布局")
    if "extraction_summary" not in tables:
        stages.append("OCR 统计索引")
    if "document_availability" not in tables or "absent_since" not in {
        row[1] for row in db.execute("PRAGMA table_info(document_availability)")
    }:
        stages.append("来源保留时间")
    return stages


def upgrade_space_error(path, stages):
    size_gib = os.path.getsize(path) / 1024 ** 3
    return RuntimeError(
        "旧库索引升级未完成（%s）：容量上限或磁盘空间不足。当前库约 %.2f GiB，"
        "升级可能需要额外接近当前库大小的临时空间（仅供参考，实际临时空间可能更多）；"
        "请检查可用空间和单库上限，或在充足空间的副本上升级。已有正文未被清理，未自动放宽配额。" % ("、".join(stages), size_gib)
    )


def open_db(path, read_only=False):
    path = os.path.abspath(os.path.expanduser(path))
    if read_only:
        if not os.path.isfile(path):
            raise FileNotFoundError("knowledge database does not exist")
        uri = Path(path).as_uri() + "?mode=ro"
        db = sqlite3.connect(uri, uri=True, timeout=30)
        try:
            db.execute("PRAGMA query_only=ON")
            db.execute("PRAGMA foreign_keys=ON")
            version = db.execute("SELECT value FROM meta WHERE key='schema_version'").fetchone()
            if version and version[0] == "1":
                db.close()
                raise ValueError("Legacy schema: migrate an explicit copy before querying")
            validate_schema(db, allow_missing=False)
            return db
        except BaseException:
            db.close()
            raise
    os.makedirs(os.path.dirname(path), exist_ok=True)
    db = sqlite3.connect(path, timeout=30)
    migration = []
    try:
        migration = upgrade_plan(db)
        if migration:
            emit(
                task="build",
                phase="migrate",
                steps=migration,
                databaseBytes=os.path.getsize(path),
                message="正在一次性升级旧库索引（%s）；可能需要额外临时空间，仍遵守容量和磁盘保留上限" % "、".join(migration),
            )
        if db.execute("PRAGMA application_id").fetchone()[0] == 0x41494B42:
            db.close()
            raise ValueError("Imported AIKB libraries are read-only; build into a personal library")
        if os.environ.get("AI_SPACE_MAX_GIB"):
            page_size = db.execute("PRAGMA page_size").fetchone()[0]
            db.execute(
                "PRAGMA max_page_count=%d"
                % int(float(os.environ["AI_SPACE_MAX_GIB"]) * 1024 ** 3 / page_size)
            )
        db.execute("PRAGMA journal_mode=WAL")
        secure_db_files(path)
        db.execute("PRAGMA synchronous=NORMAL")
        db.execute("PRAGMA foreign_keys=ON")
        db.execute("PRAGMA temp_store=MEMORY")
        has_meta = db.execute(
            "SELECT 1 FROM sqlite_master WHERE type='table' AND name='meta'"
        ).fetchone()
        if has_meta:
            version = db.execute("SELECT value FROM meta WHERE key='schema_version'").fetchone()
            if version and version[0] == "1":
                migrate_legacy_schema(db)
            else:
                validate_schema(db, allow_missing=True)
        db.executescript(
            """
            CREATE TABLE IF NOT EXISTS meta (
                key TEXT PRIMARY KEY,
                value TEXT NOT NULL
            );
            CREATE TABLE IF NOT EXISTS documents (
                id INTEGER PRIMARY KEY,
                path TEXT NOT NULL UNIQUE,
                root TEXT NOT NULL DEFAULT '',
                name TEXT NOT NULL DEFAULT '',
                category TEXT NOT NULL DEFAULT '',
                suffix TEXT NOT NULL DEFAULT '',
                modified_ms INTEGER NOT NULL DEFAULT 0,
                size INTEGER NOT NULL DEFAULT 0,
                content_hash TEXT NOT NULL DEFAULT ''
            );
            CREATE TABLE IF NOT EXISTS chunks (
                id INTEGER PRIMARY KEY,
                document_id INTEGER NOT NULL REFERENCES documents(id)
                    ON DELETE CASCADE,
                ordinal INTEGER NOT NULL,
                locator TEXT NOT NULL DEFAULT '',
                content TEXT NOT NULL,
                UNIQUE(document_id, ordinal)
            );
            CREATE INDEX IF NOT EXISTS chunks_document_idx
                ON chunks(document_id);
            CREATE VIRTUAL TABLE IF NOT EXISTS chunks_fts USING fts5(
                name, path, content,
                locator UNINDEXED, document_id UNINDEXED, chunk_id UNINDEXED,
                tokenize='unicode61 remove_diacritics 2'
            );
            CREATE TABLE IF NOT EXISTS document_availability (
                document_id INTEGER PRIMARY KEY REFERENCES documents(id) ON DELETE CASCADE,
                status TEXT NOT NULL DEFAULT 'present'
            );
            CREATE TABLE IF NOT EXISTS ignored_documents (
                document_id INTEGER PRIMARY KEY REFERENCES documents(id) ON DELETE CASCADE,
                ignored_at TEXT NOT NULL
            );
            CREATE TABLE IF NOT EXISTS seen_paths (
                path TEXT PRIMARY KEY
            );
            CREATE TABLE IF NOT EXISTS extraction_state (
                document_id INTEGER PRIMARY KEY REFERENCES documents(id) ON DELETE CASCADE,
                source_signature TEXT NOT NULL DEFAULT '',
                parser_version TEXT NOT NULL DEFAULT '',
                status TEXT NOT NULL DEFAULT 'legacy',
                issues_json TEXT NOT NULL DEFAULT '[]',
                source_kind TEXT NOT NULL DEFAULT '',
                indexed_chars INTEGER NOT NULL DEFAULT 0,
                extracted_blocks INTEGER NOT NULL DEFAULT 0,
                attempted_at TEXT NOT NULL DEFAULT ''
            );
            """
        )
        db.execute(
            "INSERT OR REPLACE INTO meta(key,value) VALUES('schema_version',?)", (SCHEMA_VERSION,)
        )
        db.execute(
            "INSERT OR IGNORE INTO meta(key,value) VALUES('library_id',?)",
            (str(uuid.uuid5(uuid.NAMESPACE_URL, str(Path(path).resolve()))),),
        )
        columns = {row[1] for row in db.execute("PRAGMA table_info(document_availability)")}
        if "absent_since" not in columns:
            db.execute(
                "ALTER TABLE document_availability ADD COLUMN absent_since TEXT NOT NULL DEFAULT ''"
            )
        # An old unseen record has no trustworthy age. Start its retention clock
        # at the explicit upgrade, never infer that it was deleted months ago.
        db.execute(
            "UPDATE document_availability SET absent_since=strftime('%Y-%m-%dT%H:%M:%SZ','now') WHERE status='unseen' AND absent_since=''"
        )
        db.execute(
            "CREATE INDEX IF NOT EXISTS document_absent_idx ON document_availability(status,absent_since,document_id)"
        )
        from failure_store import prepare, prepare_metrics

        prepare(db)
        prepare_metrics(db)
        has_names = db.execute(
            "SELECT 1 FROM sqlite_master WHERE name='document_names_fts'"
        ).fetchone()
        db.execute(
            "CREATE VIRTUAL TABLE IF NOT EXISTS document_names_fts USING fts5(name,document_id UNINDEXED,tokenize='unicode61 remove_diacritics 2')"
        )
        if not has_names:
            for ident, name in db.execute("SELECT id,name FROM documents"):
                db.execute(
                    "INSERT INTO document_names_fts(rowid,name,document_id) VALUES(?,?,?)",
                    (ident, " ".join(c for c in name.casefold() if c.isalnum()), ident),
                )
        align_fts_rowids(db)
        db.commit()
        secure_db_files(path)
        return db
    except BaseException as error:
        db.close()
        if migration and isinstance(error, sqlite3.Error) and "full" in str(error).lower():
            raise upgrade_space_error(path, migration) from error
        raise


def align_fts_rowids(db):
    """One-time migration enables indexed deletes rather than FTS full scans."""
    version = db.execute("SELECT value FROM meta WHERE key='fts_rowid_layout'").fetchone()
    if version and version[0] == "chunk-id-v1":
        return
    mismatch = db.execute("SELECT 1 FROM chunks_fts WHERE rowid != chunk_id LIMIT 1").fetchone()
    counts = db.execute(
        "SELECT (SELECT count(*) FROM chunks_fts),(SELECT count(*) FROM chunks)"
    ).fetchone()
    if mismatch or counts[0] != counts[1]:
        db.create_function("smart_fts_text", 1, fts_text)
        db.execute(
            """CREATE VIRTUAL TABLE chunks_fts_aligned USING fts5(
            name,path,content,locator UNINDEXED,document_id UNINDEXED,chunk_id UNINDEXED,
            tokenize='unicode61 remove_diacritics 2')"""
        )
        db.execute(
            """INSERT INTO chunks_fts_aligned(rowid,name,path,content,locator,document_id,chunk_id)
            SELECT c.id,smart_fts_text(d.name),smart_fts_text(d.path),smart_fts_text(c.content),
                   c.locator,c.document_id,c.id FROM chunks c JOIN documents d ON d.id=c.document_id"""
        )
        db.execute("DROP TABLE chunks_fts")
        db.execute("ALTER TABLE chunks_fts_aligned RENAME TO chunks_fts")
    db.execute("INSERT OR REPLACE INTO meta VALUES('fts_rowid_layout','chunk-id-v1')")


FTS_OPTIMIZED_KEY = "fts_optimized_at"
FTS_MERGE_PAGES = 2000  # ~8 MiB written per committed merge step.
FTS_MERGE_MAX_STEPS = 100000


def optimize_fts(db, path, changed, write=None):
    """Merge FTS5 segments after a committed build.

    Incremental builds only delete and reinsert rows; without merging, the
    index keeps superseded entries that every query scans again. Bounded
    'merge' steps commit separately, so storage limits are checked between
    steps, the WAL stays small and a pause keeps finished work. Text is
    already committed: a skipped or failed merge never fails the build.
    """
    done = db.execute("SELECT 1 FROM meta WHERE key=?", (FTS_OPTIMIZED_KEY,)).fetchone()
    if done and not changed:
        return dict(status="current")
    if done:
        knowledge_writer.invalidate(db, write)
        knowledge_writer.commit(db, write)
    emit(task="build", phase="migrate", message="正在整理检索索引以提升查询速度；正文已保存，可随时暂停，下次建库继续")
    started = time.monotonic()
    steps = 0
    try:
        if write:
            write("names")
        else:
            db.execute("INSERT INTO document_names_fts(document_names_fts) VALUES('optimize')")
        knowledge_writer.commit(db, write)
        while steps < FTS_MERGE_MAX_STEPS:
            if os.environ.get("AI_SPACE_STORAGE_DIRECTORY"):
                from knowledge_library import guard_storage

                guard_storage(
                    path,
                    float(os.environ.get("AI_SPACE_RESERVE_GIB", "2")),
                    float(os.environ.get("AI_SPACE_MAX_GIB", "32")),
                )
            before = db.total_changes
            # A negative page count merges every level down to one segment.
            if write:
                write("merge", FTS_MERGE_PAGES)
            else:
                db.execute(
                    "INSERT INTO chunks_fts(chunks_fts, rank) VALUES('merge', ?)",
                    (-FTS_MERGE_PAGES,),
                )
            knowledge_writer.commit(db, write)
            steps += 1
            if db.total_changes - before < 2:  # FTS5: no merge work remained.
                break
        else:
            return dict(status="incomplete", steps=steps)
        if write:
            write("optimized", time.strftime("%Y-%m-%dT%H:%M:%S"))
        else:
            db.execute(
                "INSERT OR REPLACE INTO meta(key,value) VALUES(?,?)",
                (FTS_OPTIMIZED_KEY, time.strftime("%Y-%m-%dT%H:%M:%S")),
            )
        knowledge_writer.commit(db, write)
    except Exception as error:
        from knowledge_library import StorageLimitError

        if not isinstance(error, (StorageLimitError, sqlite3.Error)):
            raise
        # SQLITE_FULL or a storage limit: only the current step rolls back.
        if write:
            try:
                write("rollback")
            except sqlite3.Error:
                with contextlib.suppress(sqlite3.Error):
                    db.rollback()
        else:
            with contextlib.suppress(sqlite3.Error):
                db.rollback()
        return dict(status="skipped", steps=steps, reason=str(error)[:300])
    return dict(
        status="optimized", steps=steps, elapsedMs=round((time.monotonic() - started) * 1000)
    )


def mark_availability(db, doc_id, present):
    db.execute(
        """INSERT INTO document_availability(document_id,status,absent_since)
        VALUES(?,?,CASE WHEN ?='unseen' THEN strftime('%Y-%m-%dT%H:%M:%SZ','now') ELSE '' END)
        ON CONFLICT(document_id) DO UPDATE SET status=excluded.status,
        absent_since=CASE WHEN excluded.status='present' THEN '' WHEN document_availability.status='unseen' AND document_availability.absent_since!='' THEN document_availability.absent_since ELSE excluded.absent_since END""",
        (doc_id, "present" if present else "unseen", "present" if present else "unseen"),
    )


def delete_fts_document(db, doc_id):
    db.execute(
        """DELETE FROM chunks_fts WHERE rowid IN (
        SELECT id FROM chunks WHERE document_id=?)""",
        (doc_id,),
    )


def read_exact(stream, size):
    value = stream.read(size)
    if len(value) != size:
        raise EOFError("truncated index stream")
    return value


def read_u32(stream):
    return struct.unpack("<I", read_exact(stream, 4))[0]


def read_i64(stream):
    return struct.unpack("<q", read_exact(stream, 8))[0]


def read_text(stream):
    size = read_u32(stream)
    if size > 256 * 1024 * 1024:
        raise ValueError("invalid string length")
    return read_exact(stream, size).decode("utf-8", "replace")


def iter_stream(path):
    with gzip.open(path, "rb") as stream:
        if read_exact(stream, 8) != b"UKFIDX1\n":
            raise ValueError("unsupported index stream")
        version = read_u32(stream)
        if version != 1:
            raise ValueError("unsupported index version: %s" % version)
        metadata = json.loads(read_exact(stream, read_u32(stream)).decode("utf-8", "replace"))
        total = read_u32(stream)
        if metadata.get("uiStreamItems", total) != total:
            raise ValueError("Inventory item count does not match metadata")
        for _ in range(total):
            flags = read_exact(stream, 1)[0]
            size = read_i64(stream)
            modified_ms = read_i64(stream)
            values = [read_text(stream) for _ in range(8)]
            yield total, {
                "is_dir": bool(flags & 1),
                "snapshot_only": bool(flags & 2),
                "size": size,
                "modified_ms": modified_ms,
                "path": values[0],
                "root": values[1],
                "name": values[2],
                "category": values[3],
                "content": values[4],
                "extractor": values[5],
                "ocr_status": values[6],
                "ocr_reason": values[7],
                "generated_at": metadata.get("generatedAt", ""),
            }
        if stream.read(1):
            raise ValueError("Unexpected trailing inventory data")


def iter_json(path):
    from snapshot_io import records

    generated = ""
    for key, item in records(path):
        if key == "generatedAt":
            generated = item
        if key != "item":
            continue
        yield 0, {
            "is_dir": bool(item.get("isDir")),
            "snapshot_only": str(item.get("source", "")).startswith("provider:"),
            "size": int(item.get("size", 0)),
            "modified_ms": int(item.get("modifiedMs", 0)),
            "path": item.get("path", ""),
            "root": item.get("root", ""),
            "name": item.get("name", ""),
            "category": item.get("category", ""),
            "content": item.get("content", ""),
            "generated_at": generated,
        }


def index_items(stream_path, json_path):
    if stream_path and os.path.isfile(stream_path):
        return iter_stream(stream_path)
    if json_path and os.path.isfile(json_path):
        return iter_json(json_path)
    raise FileNotFoundError("no readable Smart Space index snapshot")


def fts_text(value):
    """Make contiguous Chinese text queryable without a heavyweight segmenter."""
    value = value or ""
    value = HAN_RE.sub(r" \g<0> ", value)
    return re.sub(r"\s+", " ", value).strip()


def content_signature(item):
    content = item.get("content") or ""
    if 4096 <= len(content) <= 2 ** 20:
        value = native_worker.request(
            "signature", "%s\0%s\0%s" % (item["modified_ms"], item["size"], content)
        )
        if isinstance(value, str) and re.fullmatch("[a-f0-9]{64}", value):
            return value
    digest = hashlib.sha256()
    digest.update(str(item["modified_ms"]).encode())
    digest.update(b"\0")
    digest.update(str(item["size"]).encode())
    digest.update(b"\0")
    digest.update((item.get("content") or "").encode("utf-8", "replace"))
    return digest.hexdigest()


def split_chunks(content, target, overlap):
    if content and 4096 <= len(content) <= 2 ** 20:
        result = native_worker.request("split", content, max(300, target), max(0, overlap))
        if isinstance(result, list) and all(isinstance(part, str) and part for part in result):
            return result
    content = (content or "").replace("\x00", " ").strip()
    if not content:
        return []
    target = max(300, target)
    overlap = max(0, min(overlap, target // 3))
    chunks = []
    start = 0
    length = len(content)
    while start < length:
        ideal_end = min(length, start + target)
        end = ideal_end
        if ideal_end < length:
            floor = min(length, start + int(target * 0.65))
            candidates = [
                content.rfind(mark, floor, ideal_end)
                for mark in ("\n\n", "\n", "。", "！", "？", ". ")
            ]
            boundary = max(candidates)
            if boundary >= floor:
                end = boundary + 1
        piece = content[start:end].strip()
        if piece:
            chunks.append(piece)
        if end >= length:
            break
        start = max(start + 1, end - overlap)
    return chunks


def source_signature(item, args, ocr=None, source=None):
    try:
        if source is None:
            info = Path(item["path"]).stat()
            source = (info.st_dev, info.st_ino, info.st_mtime_ns, info.st_ctime_ns, info.st_size)
    except OSError:
        source = ("snapshot", content_signature(item))
    return native_worker.digest(
        json.dumps(
            [
                parser_version(item["path"]),
                source,
                args.chunk_size,
                args.overlap,
                bool(args.ocr if ocr is None else ocr),
                bool(args.snapshot_only),
                "table-ranges-v2",
                os.environ.get("AI_SPACE_MAX_DOCUMENT_CHARS", "8388608"),
                os.environ.get("AI_SPACE_OCR_LANGUAGES", "chi_sim+eng")
                if (args.ocr if ocr is None else ocr)
                else "",
            ],
            sort_keys=True,
        )
    )


def compatible_media_signature(item, args, state, source):
    """Upgrade a recognized old media signature, without rerunning or discarding OCR.

    The old signature bound mtime/size, parser and chunk settings. Only media
    whose parser policy is unchanged qualifies; text/Office safety and table
    changes still require extraction. This establishes the stronger source
    identity for subsequent updates, not a retroactive content-hash guarantee.
    """
    if (
        args.force
        or args.ocr
        or args.snapshot_only
        or not state
        or len(source) != 5
        or Path(item["path"]).suffix.lower() not in (IMAGE_SUFFIXES | {".pdf"})
        or state[2] != parser_version(item["path"])
    ):
        return None
    from text_safety import document_char_limit

    if state[3] > document_char_limit():
        return None
    for ocr in (False, True):
        if ocr and os.environ.get("AI_SPACE_OCR_LANGUAGES", "chi_sim+eng") != "chi_sim+eng":
            continue
        payload = [state[2], (source[2], source[4]), args.chunk_size, args.overlap, ocr, False]
        legacy = hashlib.sha256(json.dumps(payload, sort_keys=True).encode()).hexdigest()
        if legacy == state[0]:
            upgraded = source_signature(item, args, ocr=ocr, source=source)
            if upgraded == source_signature(item, args, ocr=ocr):
                return upgraded
    return None


def extraction_counts(db):
    exists = db.execute("SELECT 1 FROM sqlite_master WHERE name='extraction_state'").fetchone()
    if not exists:
        return {"legacy": db.execute("SELECT count(*) FROM documents").fetchone()[0]}
    return dict(
        db.execute(
            """SELECT coalesce(e.status,'legacy'),count(*) FROM documents d
        LEFT JOIN extraction_state e ON e.document_id=d.id GROUP BY coalesce(e.status,'legacy')"""
        )
    )


def indexed_chunks(chunks, name, path):
    """Batch FTS input for the compatibility writer, keeping row order and locators."""

    def flush(batch):
        bodies = [
            piece.split("\n", 1)[1] if piece.startswith("[文档: ") and "\n" in piece else piece
            for _, piece in batch
        ]
        texts = [name, path, *bodies]
        normalized = native_worker.request("fts", texts) if sum(map(len, bodies)) >= 256 else None
        if not (
            isinstance(normalized, list)
            and len(normalized) == len(texts)
            and all(isinstance(v, str) for v in normalized)
        ):
            normalized = list(map(fts_text, texts))
        for (locator, piece), body in zip(batch, normalized[2:]):
            yield locator, piece, normalized[0], normalized[1], body

    for batch in chunk_batches(chunks):
        yield from flush(batch)


def chunk_batches(chunks):
    # Always split at the 128-piece storage check, even for irregular lengths.
    batch = []
    size = 0
    for number, item in enumerate(chunks, 1):
        batch.append(item)
        size += len(item[1])
        if size >= 65536 or len(batch) >= 32 or number % 128 == 0:
            yield batch
            batch, size = [], 0
    if batch:
        yield batch


def chunks_from_blocks(blocks, name, target, overlap):
    """Coalesce small paragraphs without losing page or table-row boundaries."""
    pending = []
    start = end = ""
    length = 0

    def pieces():
        locator = start if start == end else start + " — " + end
        for part in split_chunks("\n".join(pending), target, overlap):
            yield locator, "[文档: %s | %s]\n%s" % (name, locator, part)

    for locator, content in blocks:
        if not content.strip():
            continue
        table_row = "工作表:" in locator or "表格" in locator
        table_boundary = (
            table_row
            and start
            and re.sub(r" 行\d+.*$", "", start) != re.sub(r" 行\d+.*$", "", locator)
        )
        page_boundary = start.startswith("第 ") and start.split(" | ")[0] != locator.split(" | ")[0]
        section_boundary = ("章节:" in start or "章节:" in locator) and (
            start.split(" | ")[0] != locator.split(" | ")[0]
        )
        if pending and (
            length + len(content) > target or table_boundary or page_boundary or section_boundary
        ):
            yield from pieces()
            pending, length = [], 0
        if not pending:
            start = locator
        end = locator
        pending.append(content)
        length += len(content) + 1
        if length >= target:
            yield from pieces()
            pending, length = [], 0
    if pending:
        yield from pieces()


@contextlib.contextmanager
def build_lock(path):
    path = str(Path(path).expanduser().resolve())
    os.makedirs(os.path.dirname(path), exist_ok=True)
    descriptor = os.open(path + ".build.lock", os.O_CREAT | os.O_RDWR, 0o600)
    try:
        try:
            fcntl.flock(descriptor, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            raise RuntimeError("another knowledge build is already running")
        yield
    finally:
        os.close(descriptor)


def inventory_metadata(stream_path, json_path):
    if stream_path:
        with gzip.open(stream_path, "rb") as source:
            if source.read(8) != b"UKFIDX1\n":
                raise ValueError("Invalid inventory stream")
            header = source.read(8)
            if len(header) != 8:
                raise ValueError("Truncated inventory header")
            version, length = struct.unpack("<II", header)
            if version != 1 or length > 16 * 1024 ** 2:
                raise ValueError("Unsupported inventory header")
            data = source.read(length)
            if len(data) != length:
                raise ValueError("Truncated inventory metadata")
            value = json.loads(data)
    else:
        from snapshot_io import metadata

        value = metadata(json_path)
    if stream_path and json_path and Path(json_path).is_file():
        from snapshot_io import metadata

        canonical = metadata(json_path)
        if canonical.get("generation") != value.get("generation"):
            raise ValueError("文件清单与流式索引版本不一致，请重新执行第 1 步扫描；已有知识保留")
    if value.get("errors") or value.get("stats", {}).get("truncated"):
        raise ValueError(
            "Inventory contains read failures or is incomplete; existing knowledge retained"
        )
    return value


def build(args):
    inventory = inventory_metadata(args.index_stream, args.index_json)
    from knowledge_library import storage_plan, guard_storage

    os.environ.setdefault("AI_SPACE_STORAGE_DIRECTORY", str(Path(args.db).resolve().parent))
    os.environ.setdefault("AI_SPACE_RESERVE_GIB", "2")
    os.environ.setdefault("AI_SPACE_MAX_GIB", "32")
    storage_plan(
        Path(args.db).resolve().parent,
        0,
        float(os.environ["AI_SPACE_RESERVE_GIB"]),
        float(os.environ["AI_SPACE_MAX_GIB"]),
    )
    guard_storage(
        args.db, float(os.environ["AI_SPACE_RESERVE_GIB"]), float(os.environ["AI_SPACE_MAX_GIB"])
    )
    if args.force:
        os.environ["AI_SPACE_OCR_BYPASS_CACHE"] = "1"
    with build_lock(args.db):
        build_locked(args, inventory)


def build_locked(args, inventory=None):
    if inventory is None:
        inventory = inventory_metadata(args.index_stream, args.index_json)
    from local_path_policy import PathBoundaries, excluded, local_read_allowed

    inv_roots = inventory.get("roots", [])
    inv_excludes = inventory.get("excludedRoots", [])
    excluded_bounds = PathBoundaries(inv_excludes, inv_roots)
    root_bounds = PathBoundaries(inv_roots)
    db = open_db(args.db)
    retry_ids = set(getattr(args, "retry_document_id", []))
    if retry_ids:
        if len(retry_ids) > 200 or any(i <= 0 for i in retry_ids):
            db.close()
            raise ValueError("Select between 1 and 200 existing documents")
        ids = {
            row[0]
            for row in db.execute(
                "SELECT id FROM documents WHERE id IN (" + ",".join("?" for i in retry_ids) + ")",
                sorted(retry_ids),
            )
        }
        if not retry_ids.issubset(ids):
            db.close()
            raise ValueError("Selected retry records changed; refresh the failure list")
    write = knowledge_writer.load(db)
    if write:
        write("clear_seen")
    else:
        db.execute("DELETE FROM seen_paths")
    processed = documents = chunks_count = updated = reused = 0
    legacy_reused = retained_ocr = 0
    previous_failures_skipped = 0
    total = 0
    generated_at = ""
    last_progress = 0.0
    last_commit = time.monotonic()
    invalidate_pending = True
    last_guard_check = 0.0
    dirty_writes = False
    seen_paths_set = set()
    storage_dir_set = bool(os.environ.get("AI_SPACE_STORAGE_DIRECTORY"))
    cache_only_ocr = os.environ.get("AI_SPACE_OCR_CACHE_ONLY") == "1"
    ocr_cache_dir = os.environ.get("AI_SPACE_OCR_CACHE_DIR", "")
    ocr_langs = os.environ.get("AI_SPACE_OCR_LANGUAGES", "chi_sim+eng")

    def flush_seen():
        nonlocal dirty_writes
        if not seen_paths_set:
            return
        if write:
            write("seen", list(seen_paths_set))
        else:
            db.executemany(
                "INSERT OR IGNORE INTO seen_paths(path) VALUES(?)", ((p,) for p in seen_paths_set)
            )
        dirty_writes = True
        seen_paths_set.clear()

    def checkpoint(force=False):
        nonlocal last_commit, dirty_writes
        if not dirty_writes:
            return
        now = time.monotonic()
        if write:
            if not write("checkpoint", (int((now - last_commit) * 1000), processed, force)):
                return
        elif force or now - last_commit >= 5 or (processed and processed % 50 == 0):
            db.commit()
        else:
            return
        last_commit = now
        dirty_writes = False

    def chunk_count(doc_id):
        return db.execute("SELECT count(*) FROM chunks WHERE document_id=?", (doc_id,)).fetchone()[
            0
        ]

    def update_availability(doc_id, present):
        if write:
            write("mark", (doc_id, present))
        else:
            mark_availability(db, doc_id, present)

    extraction_backends = {}

    def report_extraction(count):
        unit = "blocks"
        force = isinstance(count, dict) and count.get("force", False)
        if isinstance(count, dict):
            unit, count = count.get("unit", "blocks"), count.get("value", 0)
        nonlocal last_progress
        now = time.monotonic()
        if not force and unit != "currentPage" and now - last_progress < 0.25:
            return
        last_progress = now
        emit(
            task="build",
            phase="extract-start" if unit == "currentPage" else "extract",
            processed=processed,
            total=total,
            path=path,
            documents=documents,
            chunks=chunks_count,
            updated=updated,
            reused=reused,
            retainedOcr=retained_ocr,
            **{unit: count},
        )

    try:
        for total, item in index_items(args.index_stream, args.index_json):
            checkpoint()  # Only between documents, never inside an extraction savepoint.
            processed += 1
            generated_at = item.get("generated_at") or generated_at
            item_path = item["path"]
            if item["is_dir"] or not item_path:
                continue
            is_abs = os.path.isabs(item_path)
            path = os.path.abspath(item_path)
            lstat_res = None
            is_symlink = False
            if not item.get("snapshot_only", False) and is_abs:
                try:
                    lstat_res = os.lstat(path)
                    is_symlink = stat.S_ISLNK(lstat_res.st_mode)
                except OSError:
                    lstat_res = None
            if is_abs:
                is_excl = (
                    excluded(item_path, inv_excludes)
                    if is_symlink
                    else excluded_bounds.matches(item_path)
                )
                if is_excl:
                    continue
            # Recheck immediately before extraction as well as at merge time.
            # Old inventories may lack source flags, so roots also bound reads.
            if item.get("snapshot_only", False):
                provider_snapshot = True
            elif "roots" not in inventory:
                provider_snapshot = False
            elif is_symlink:
                provider_snapshot = not local_read_allowed(item_path, inv_roots, inv_excludes)
            else:
                provider_snapshot = not (
                    is_abs
                    and not excluded_bounds.matches(item_path)
                    and root_bounds.matches(item_path)
                )
            # Indexed point lookups keep the working set independent of the
            # number of documents and see changes made earlier in this batch.
            old = db.execute(
                """SELECT d.id, i.document_id, e.source_signature, e.status,
                          e.parser_version, e.indexed_chars
                   FROM documents d LEFT JOIN extraction_state e ON e.document_id=d.id
                   LEFT JOIN ignored_documents i ON i.document_id=d.id WHERE d.path=?""",
                (path,),
            ).fetchone()
            if retry_ids and (not old or old[0] not in retry_ids):
                continue
            if args.include_root and not any(
                path == root or path.startswith(root + os.sep) for root in args.include_root
            ):
                continue
            seen_paths_set.add(path)
            if len(seen_paths_set) >= 512:
                flush_seen()
            dot = path.rfind(".")
            slash = path.rfind(os.sep)
            suffix = path[dot + 1 :].lower() if dot > slash + 1 else ""
            if (
                "." + suffix not in SUPPORTED_SUFFIXES
                and not item.get("content", "").strip()
                and not retry_ids
            ):
                continue
            if getattr(args, "ocr_only", False) and "." + suffix not in (IMAGE_SUFFIXES | {".pdf"}):
                continue
            if storage_dir_set:
                now_mono = time.monotonic()
                if processed == 1 or processed % 256 == 0 or now_mono - last_guard_check >= 1.0:
                    from knowledge_library import guard_storage

                    guard_storage(
                        args.db,
                        float(os.environ.get("AI_SPACE_RESERVE_GIB", "2")),
                        float(os.environ.get("AI_SPACE_MAX_GIB", "32")),
                    )
                    last_guard_check = now_mono
            source = None
            try:
                if provider_snapshot:
                    raise OSError("provider snapshot")
                if lstat_res is not None and not is_symlink:
                    source_stat = lstat_res
                else:
                    source_stat = Path(path).stat()
                source = (
                    source_stat.st_dev,
                    source_stat.st_ino,
                    source_stat.st_mtime_ns,
                    source_stat.st_ctime_ns,
                    source_stat.st_size,
                )
                item["size"] = source_stat.st_size
                item["modified_ms"] = source_stat.st_mtime_ns // 1000000
            except OSError:
                source = ("snapshot", content_signature(item))
            signature = source_signature(item, args, source=source)
            if old and old[1] is not None and old[0] not in retry_ids:
                reused += 1
                documents += 1
                chunks_count += chunk_count(old[0])
                continue
            if old and old[0] in retry_ids:
                if write:
                    write("retry", old[0])
                else:
                    db.execute("DELETE FROM ignored_documents WHERE document_id=?", (old[0],))
                dirty_writes = True
            state = old[2:] if old and old[2] is not None else None
            compatible = compatible_media_signature(item, args, state, source)
            if compatible:
                state = (compatible, *state[1:])
            ocr_only_mode = getattr(args, "ocr_only", False)
            is_media = "." + suffix in (IMAGE_SUFFIXES | {".pdf"})
            alternate = None
            if (
                state
                and not args.force
                and state[0] != signature
                and (state[1] == "complete" or (is_media and not args.ocr))
            ):
                alternate = source_signature(item, args, ocr=not args.ocr, source=source)
            decision = knowledge_writer.reuse(
                write, state, signature, alternate, args.force, is_media, args.ocr, ocr_only_mode
            )
            if decision == 2:
                if compatible:
                    if write:
                        write("signature", (compatible, old[0]))
                    else:
                        db.execute(
                            "UPDATE extraction_state SET source_signature=? WHERE document_id=?",
                            (compatible, old[0]),
                        )
                    dirty_writes = True
                    legacy_reused += 1
                reused += 1
                continue
            if (
                cache_only_ocr
                and args.ocr
                and ocr_only_mode
                and not args.force
                and "." + suffix in IMAGE_SUFFIXES
                and state
                and state[1] == "partial"
                and len(source) == 5
                and state[0] == source_signature(item, args, ocr=False, source=source)
            ):
                rev = (source[0], source[1], source[4], source[2], source[3])
                cache_key = hashlib.sha256(
                    (
                        os.path.realpath(path)
                        + "|"
                        + str(rev)
                        + "|image|"
                        + EXTRACTOR_VERSION
                        + "|"
                        + ocr_langs
                    ).encode()
                ).hexdigest()
                if not ocr_cache_dir or not os.path.isfile(
                    os.path.join(ocr_cache_dir, cache_key + ".txt")
                ):
                    reused += 1
                    documents += 1
                    chunks_count += chunk_count(old[0])
                    continue
            if (
                cache_only_ocr
                and args.ocr
                and ocr_only_mode
                and not args.force
                and suffix == "pdf"
                and state
                and state[1] == "partial"
                and len(source) == 5
                and state[0] == source_signature(item, args, ocr=False, source=source)
            ):
                raw_issues = db.execute(
                    "SELECT issues_json FROM extraction_state WHERE document_id=?", (old[0],)
                ).fetchone()[0]
                try:
                    parsed_issues = json.loads(raw_issues) if raw_issues else []
                except ValueError:
                    parsed_issues = []
                pdf_ocr_pages = [
                    int(msg.split(":", 1)[1])
                    for msg in parsed_issues
                    if isinstance(msg, str)
                    and msg.startswith("page_needs_ocr:")
                    and msg.split(":", 1)[1].isdigit()
                ]
                if pdf_ocr_pages:
                    rev = (source[0], source[1], source[4], source[2], source[3])
                    real_path = os.path.realpath(path)
                    has_cached_page = bool(ocr_cache_dir) and any(
                        os.path.isfile(
                            os.path.join(
                                ocr_cache_dir,
                                hashlib.sha256(
                                    (
                                        real_path
                                        + "|"
                                        + str(rev)
                                        + "|"
                                        + str(page_no)
                                        + "|"
                                        + EXTRACTOR_VERSION
                                        + "|"
                                        + ocr_langs
                                    ).encode()
                                ).hexdigest()
                                + ".txt",
                            )
                        )
                        for page_no in pdf_ocr_pages
                    )
                    if not has_cached_page:
                        reused += 1
                        documents += 1
                        chunks_count += chunk_count(old[0])
                        continue
            if decision:
                if compatible:
                    if write:
                        write("signature", (compatible, old[0]))
                    else:
                        db.execute(
                            "UPDATE extraction_state SET source_signature=? WHERE document_id=?",
                            (compatible, old[0]),
                        )
                    dirty_writes = True
                    legacy_reused += 1
                reused += 1
                previous_failures_skipped += int(state[1] in {"failed", "missing"})
                documents += 1
                chunks_count += chunk_count(old[0])
            else:
                if storage_dir_set:
                    from knowledge_library import guard_storage

                    guard_storage(
                        args.db,
                        float(os.environ.get("AI_SPACE_RESERVE_GIB", "2")),
                        float(os.environ.get("AI_SPACE_MAX_GIB", "32")),
                    )
                    last_guard_check = time.monotonic()
                dirty_writes = True
                # A checkpoint may survive a paused build. Its FTS segments
                # must remain eligible for merging on the next unchanged run.
                if invalidate_pending:
                    knowledge_writer.invalidate(db, write)
                    invalidate_pending = False
                if write:
                    doc_id = write(
                        "document",
                        (
                            old[0] if old else None,
                            path,
                            item["root"],
                            item["name"],
                            item["category"],
                            suffix,
                            item["modified_ms"],
                            item["size"],
                            " ".join(c for c in item["name"].casefold() if c.isalnum()),
                        ),
                    )
                else:
                    if old:
                        doc_id = old[0]
                        db.execute(
                            """UPDATE documents SET root=?,name=?,category=?,suffix=?,
                            modified_ms=?,size=? WHERE id=?""",
                            (
                                item["root"],
                                item["name"],
                                item["category"],
                                suffix,
                                item["modified_ms"],
                                item["size"],
                                doc_id,
                            ),
                        )
                    else:
                        cursor = db.execute(
                            """INSERT INTO documents(
                            path,root,name,category,suffix,modified_ms,size,content_hash)
                            VALUES(?,?,?,?,?,?,?,?)""",
                            (
                                path,
                                item["root"],
                                item["name"],
                                item["category"],
                                suffix,
                                item["modified_ms"],
                                item["size"],
                                "",
                            ),
                        )
                        doc_id = cursor.lastrowid
                    db.execute("DELETE FROM document_names_fts WHERE rowid=?", (doc_id,))
                    db.execute(
                        "INSERT INTO document_names_fts(rowid,name,document_id) VALUES(?,?,?)",
                        (
                            doc_id,
                            " ".join(c for c in item["name"].casefold() if c.isalnum()),
                            doc_id,
                        ),
                    )
                    db.execute("SAVEPOINT extract_document")
                result = Extraction(path, ocr=args.ocr, progress=report_extraction)
                report_extraction(dict(unit="blocks", value=0, force=True))
                count = indexed_chars = 0
                previous_chunks = (
                    db.execute(
                        "SELECT count(*) FROM chunks WHERE document_id=?", (doc_id,)
                    ).fetchone()[0]
                    if retry_ids or (old and "." + suffix in (IMAGE_SUFFIXES | {".pdf"}))
                    else 0
                )
                digest = hashlib.sha256()
                try:
                    if write:
                        write("replace_body", doc_id)
                    else:
                        delete_fts_document(db, doc_id)
                        db.execute("DELETE FROM chunks WHERE document_id=?", (doc_id,))
                    use_snapshot = (
                        args.snapshot_only or provider_snapshot or not Path(path).is_file()
                    )
                    if "." + suffix in IMAGE_SUFFIXES and not args.ocr and item.get("content"):
                        use_snapshot = True
                    if use_snapshot:
                        if (
                            old
                            and not Path(path).is_file()
                            and not args.snapshot_only
                            and not provider_snapshot
                        ):
                            # Offline/removable sources must not erase good text.
                            raise FileNotFoundError(
                                "source missing; previous indexed text retained"
                            )
                        result.kind = "snapshot"
                        result.partial("preview_only:original_not_extracted")
                        blocks = [("预览快照（非完整正文）", item.get("content", ""))]
                    else:
                        blocks = result
                    pieces = chunks_from_blocks(blocks, item["name"], args.chunk_size, args.overlap)
                    for batch in chunk_batches(pieces):
                        if count % 128 == 0 and storage_dir_set:
                            guard_storage(
                                args.db,
                                float(os.environ.get("AI_SPACE_RESERVE_GIB", "2")),
                                float(os.environ.get("AI_SPACE_MAX_GIB", "32")),
                            )
                        if write:
                            write("chunks", (doc_id, count, item["name"], path, batch))
                        else:
                            for n, (locator, piece, fts_name, fts_path, fts_body) in enumerate(
                                indexed_chunks(batch, item["name"], path), count
                            ):
                                cursor = db.execute(
                                    "INSERT INTO chunks(document_id,ordinal,locator,content) VALUES(?,?,?,?)",
                                    (doc_id, n, locator, piece),
                                )
                                db.execute(
                                    """INSERT INTO chunks_fts(rowid,name,path,content,locator,document_id,chunk_id)
                                    VALUES(?,?,?,?,?,?,?)""",
                                    (
                                        cursor.lastrowid,
                                        fts_name,
                                        fts_path,
                                        fts_body,
                                        locator,
                                        doc_id,
                                        cursor.lastrowid,
                                    ),
                                )
                        for _, piece in batch:
                            indexed_chars += len(piece)
                            digest.update(piece.encode("utf-8"))
                        count += len(batch)
                    backend = "snapshot" if use_snapshot else getattr(result, "backend", "python")
                    extraction_backends[backend] = extraction_backends.get(backend, 0) + 1
                    if signature != source_signature(
                        item, args, source=source if provider_snapshot else None
                    ):
                        raise RuntimeError("source changed during extraction; retry required")
                    if retry_ids and previous_chunks and not count:
                        raise RuntimeError(
                            "Retry produced no new text; previous indexed body retained"
                        )
                    keep_ocr = (
                        not args.ocr
                        and previous_chunks
                        and "." + suffix in (IMAGE_SUFFIXES | {".pdf"})
                        and any(
                            issue == "image_needs_ocr" or issue.startswith("page_needs_ocr:")
                            for issue in result.issues
                        )
                    )
                    if keep_ocr:
                        # A text-only refresh cannot replace richer existing OCR
                        # with an empty image or a PDF's text layer alone.
                        if write:
                            write("restore")
                        else:
                            db.execute("ROLLBACK TO extract_document")
                            db.execute("RELEASE extract_document")
                        result.partial("previous_ocr_body_retained:refresh_with_ocr")
                        count, indexed_chars = db.execute(
                            "SELECT count(*),coalesce(sum(length(content)),0) FROM chunks WHERE document_id=?",
                            (doc_id,),
                        ).fetchone()
                        retained_ocr += 1
                    else:
                        if not count and result.status == "complete":
                            result.status = "no_text"
                        if write:
                            write("finish", (doc_id, digest.hexdigest()))
                        else:
                            db.execute(
                                "UPDATE documents SET content_hash=? WHERE id=?",
                                (digest.hexdigest(), doc_id),
                            )
                            db.execute("RELEASE extract_document")
                        updated += 1
                except Exception as error:
                    try:
                        if write:
                            write("restore")
                        else:
                            db.execute("ROLLBACK TO extract_document")
                            db.execute("RELEASE extract_document")
                    except sqlite3.Error:
                        db.rollback()
                        raise error  # SQLITE_FULL may already roll back the transaction.
                    from knowledge_library import StorageLimitError

                    if isinstance(error, (StorageLimitError, InterruptedError)) or (
                        isinstance(error, sqlite3.Error) and "full" in str(error).lower()
                    ):
                        raise
                    result.status = "missing" if isinstance(error, FileNotFoundError) else "failed"
                    result.issues = [
                        (str(error) or type(error).__name__)[:500],
                        "previous_chunks_retained",
                    ]
                    count, indexed_chars = db.execute(
                        "SELECT count(*),coalesce(sum(length(content)),0) FROM chunks WHERE document_id=?",
                        (doc_id,),
                    ).fetchone()
                    from knowledge_library import describe_issue

                    emit(
                        task="build",
                        phase="extraction-error",
                        path=path,
                        status=result.status,
                        error=result.issues[0],
                        errorDescription=describe_issue(result.issues[0]),
                    )
                stored_signature = (
                    source_signature(item, args, ocr=False, source=source)
                    if (
                        cache_only_ocr
                        and args.ocr
                        and result.status not in {"failed", "missing"}
                        and any(
                            issue == "image_needs_ocr" or issue.startswith("page_needs_ocr:")
                            for issue in result.issues
                        )
                    )
                    else signature
                )
                if write:
                    from failure_store import extraction_metrics, failure_category

                    write(
                        "state",
                        (
                            doc_id,
                            stored_signature,
                            parser_version(path),
                            result.status,
                            json.dumps(result.issues, ensure_ascii=False),
                            result.kind,
                            indexed_chars,
                            result.blocks,
                            time.strftime("%Y-%m-%dT%H:%M:%S"),
                            failure_category(result.status, result.issues),
                            extraction_metrics(result.status, result.issues, result.kind),
                        ),
                    )
                else:
                    db.execute(
                        """INSERT OR REPLACE INTO extraction_state(
                        document_id,source_signature,parser_version,status,issues_json,source_kind,
                        indexed_chars,extracted_blocks,attempted_at) VALUES(?,?,?,?,?,?,?,?,?)""",
                        (
                            doc_id,
                            stored_signature,
                            parser_version(path),
                            result.status,
                            json.dumps(result.issues, ensure_ascii=False),
                            result.kind,
                            indexed_chars,
                            result.blocks,
                            time.strftime("%Y-%m-%dT%H:%M:%S"),
                        ),
                    )
                    from failure_store import store_category, store_metrics

                    store_category(db, doc_id, result.status, result.issues)
                    store_metrics(db, doc_id, result.status, result.issues, result.kind)
                documents += 1
                chunks_count += count
                if retry_ids or (args.ocr and "." + suffix in (IMAGE_SUFFIXES | {".pdf"})):
                    checkpoint(force=True)  # Completed OCR/retry documents survive pause.
            report = (dirty_writes and processed % 50 == 0) or processed % 250 == 0
            checkpoint()
            if report:
                emit(
                    task="build",
                    phase="build",
                    processed=processed,
                    total=total,
                    documents=documents,
                    chunks=chunks_count,
                    updated=updated,
                    reused=reused,
                    legacySignaturesReused=legacy_reused,
                    retainedOcr=retained_ocr,
                )
        flush_seen()
        stale_count = 0
        removed_ids = set()
        prune = getattr(args, "prune_unseen", False) and not args.ocr_only
        if not retry_ids:
            for ident, path in db.execute(
                "SELECT id,path FROM documents WHERE path NOT IN (SELECT path FROM seen_paths)"
            ):
                if args.include_root and not any(
                    path == root or path.startswith(root + os.sep) for root in args.include_root
                ):
                    continue
                stale_count += 1
                if prune:
                    removed_ids.add(ident)
        # Absence in a manifest is not proof that the user deleted a file.
        # Retain knowledge by default, including removed roots/unmounted disks.
        if retry_ids:
            for doc_id in retry_ids:
                document_path = db.execute(
                    "SELECT path FROM documents WHERE id=?", (doc_id,)
                ).fetchone()[0]
                present = Path(document_path).is_file()
                update_availability(doc_id, present)
        elif args.include_root:
            selected_roots = [os.path.abspath(root) for root in args.include_root]
            for doc_id, document_path in db.execute("SELECT id,path FROM documents"):
                absolute = os.path.abspath(document_path)
                if any(
                    absolute == root or absolute.startswith(root + os.sep)
                    for root in selected_roots
                ):
                    present = (
                        db.execute("SELECT 1 FROM seen_paths WHERE path=?", (absolute,)).fetchone()
                        is not None
                    )
                    update_availability(doc_id, present)
        elif write:
            write("availability")
        else:
            db.execute(
                """INSERT INTO document_availability(document_id,status,absent_since)
                SELECT id,CASE WHEN path IN (SELECT path FROM seen_paths) THEN 'present' ELSE 'unseen' END,
                CASE WHEN path IN (SELECT path FROM seen_paths) THEN '' ELSE strftime('%Y-%m-%dT%H:%M:%SZ','now') END FROM documents WHERE 1
                ON CONFLICT(document_id) DO UPDATE SET status=excluded.status,
                absent_since=CASE WHEN excluded.status='present' THEN '' WHEN document_availability.status='unseen' AND document_availability.absent_since!='' THEN document_availability.absent_since ELSE excluded.absent_since END"""
            )
        # Explicit exclusions revoke indexed local copies. Only accumulate IDs
        # that will actually be removed, even for a large disconnected drive.
        if inv_excludes:
            for ident, path in db.execute("SELECT id,path FROM documents"):
                if os.path.isabs(path) and (
                    excluded(path, inv_excludes)
                    if os.path.islink(path)
                    else excluded_bounds.matches(path)
                ):
                    removed_ids.add(ident)
        if write:
            for ids in knowledge_writer.batches(removed_ids, 200):
                write("remove", ids)
        else:
            for doc_id in removed_ids:
                delete_fts_document(db, doc_id)
                db.execute("DELETE FROM document_names_fts WHERE rowid=?", (doc_id,))
                db.execute("DELETE FROM documents WHERE id=?", (doc_id,))
        # Recover derived rows left by interrupted/older builders. This never
        # deletes document text, only FTS entries without a matching raw chunk.
        repair_needed = not db.execute(
            "SELECT 1 FROM meta WHERE key='fts_orphans_checked_v1'"
        ).fetchone()
        orphans_removed = 0
        if not retry_ids and repair_needed:
            if write:
                orphans_removed = write("orphans")
            else:
                orphans_removed = db.execute(
                    """DELETE FROM chunks_fts WHERE rowid IN (
                SELECT f.rowid FROM chunks_fts f LEFT JOIN chunks c ON c.id=f.chunk_id
                WHERE c.id IS NULL OR c.document_id != f.document_id)"""
                ).rowcount
                db.execute("INSERT OR REPLACE INTO meta VALUES('fts_orphans_checked_v1','1')")
        if write:
            write("clear_seen")
        else:
            db.execute("DELETE FROM seen_paths")
        if not args.include_root and not retry_ids:
            db.execute(
                "INSERT OR REPLACE INTO meta(key,value) VALUES('index_generated_at',?)",
                (generated_at,),
            )
        db.execute(
            "INSERT OR REPLACE INTO meta(key,value) VALUES(?,?)",
            (
                "last_retry_at"
                if retry_ids
                else "last_scoped_build_at"
                if args.include_root
                else "last_build_at",
                time.strftime("%Y-%m-%dT%H:%M:%S"),
            ),
        )
        if retry_ids:
            states = dict(
                db.execute(
                    "SELECT status,count(*) FROM extraction_state WHERE document_id IN ("
                    + ",".join("?" for i in retry_ids)
                    + ") GROUP BY status",
                    sorted(retry_ids),
                )
            )
        else:
            db.execute(
                "INSERT OR REPLACE INTO meta(key,value) VALUES('extractor_version',?)",
                (EXTRACTOR_VERSION,),
            )
            states = extraction_counts(db)
            db.execute(
                "INSERT OR REPLACE INTO meta(key,value) VALUES('body_source',?)",
                (
                    "preview"
                    if args.snapshot_only
                    else "mixed:original-files+legacy"
                    if states.get("legacy")
                    else "original-files",
                ),
            )
        if invalidate_pending and (retry_ids or removed_ids or orphans_removed):
            knowledge_writer.invalidate(db, write)
        knowledge_writer.commit(db, write)
        # Retries touch at most 200 documents; leave merging to the next build.
        index_maintenance = (
            dict(status="deferred")
            if retry_ids
            else optimize_fts(db, args.db, bool(updated or removed_ids or orphans_removed), write)
        )
        final_docs = (
            documents if retry_ids else db.execute("SELECT COUNT(*) FROM documents").fetchone()[0]
        )
        final_chunks = (
            chunks_count if retry_ids else db.execute("SELECT COUNT(*) FROM chunks").fetchone()[0]
        )
        emit(
            done=True,
            task="build",
            documents=final_docs,
            chunks=final_chunks,
            updated=updated,
            reused=reused,
            legacySignaturesReused=legacy_reused,
            retainedOcr=retained_ocr,
            previousFailuresSkipped=previous_failures_skipped,
            deleted=len(removed_ids),
            retainedAbsent=max(0, stale_count - len(removed_ids)),
            extractionStates=states,
            scope="selected-documents"
            if retry_ids
            else "selected-roots"
            if args.include_root
            else "full-manifest",
            indexMaintenance=index_maintenance,
            writeBackend="rust" if write else "python",
            extractionBackends=extraction_backends,
            dbBytes=os.path.getsize(args.db),
        )
    finally:
        db.close()


def search(args):
    # Compatibility CLI; GUI, Skill and this entry use the same bounded core.
    from knowledge_library import search_libraries

    emit(**search_libraries(args.query, args.db, False, args.limit, 2000))


def stats(args):
    db = open_db(args.db, read_only=True)
    try:
        documents = db.execute("SELECT COUNT(*) FROM documents").fetchone()[0]
        chunks = db.execute("SELECT COUNT(*) FROM chunks").fetchone()[0]
        emit(
            done=True,
            task="stats",
            documents=documents,
            chunks=chunks,
            extractionStates=extraction_counts(db),
            dbBytes=os.path.getsize(args.db) if os.path.exists(args.db) else 0,
            lastBuild=dict(
                db.execute("SELECT key,value FROM meta WHERE key='last_build_at'").fetchall()
            ).get("last_build_at", ""),
        )
    finally:
        db.close()


def issues(args):
    from knowledge_library import issue_fields

    db = open_db(args.db, read_only=True)
    try:
        exists = db.execute("SELECT 1 FROM sqlite_master WHERE name='extraction_state'").fetchone()
        rows = (
            db.execute(
                """SELECT d.path,e.status,e.issues_json,e.source_kind,e.indexed_chars
            FROM extraction_state e JOIN documents d ON d.id=e.document_id
            WHERE e.status NOT IN ('complete','no_text') ORDER BY d.path LIMIT ?""",
                (max(1, min(args.limit, 10000)),),
            ).fetchall()
            if exists
            else []
        )
        emit(
            done=True,
            task="issues",
            extractionStates=extraction_counts(db),
            results=[
                dict(
                    path=p,
                    status=s,
                    issues=json.loads(j),
                    extractor=k,
                    indexedChars=n,
                    **issue_fields(json.loads(j)),
                )
                for p, s, j, k, n in rows
            ],
        )
    finally:
        db.close()


def parser():
    root = argparse.ArgumentParser()
    commands = root.add_subparsers(dest="command", required=True)
    build_parser = commands.add_parser("build")
    build_parser.add_argument("--index-stream", default="")
    build_parser.add_argument("--index-json", default="")
    build_parser.add_argument("--db", required=True)
    build_parser.add_argument("--chunk-size", type=int, default=1200)
    build_parser.add_argument("--overlap", type=int, default=120)
    build_parser.add_argument(
        "--ocr",
        action="store_true",
        default=False,
        help="explicitly enable OCR (default is text-only)",
    )
    build_parser.add_argument(
        "--no-ocr",
        dest="ocr",
        action="store_false",
        help="text-only pass; missing OCR is explicitly partial",
    )
    build_parser.add_argument(
        "--ocr-only", action="store_true", help="only pending images/PDF; preserve text documents"
    )
    build_parser.add_argument(
        "--prune-unseen",
        action="store_true",
        help="explicitly delete documents absent from the complete manifest; default retains their text",
    )
    build_parser.add_argument("--force", action="store_true", help="ignore extraction cache")
    build_parser.add_argument(
        "--retry-document-id",
        action="append",
        type=int,
        default=[],
        help="explicitly retry these existing documents; never prune or alter other availability flags",
    )
    build_parser.add_argument(
        "--snapshot-only", action="store_true", help="compatibility import; always marked partial"
    )
    build_parser.add_argument(
        "--include-root",
        action="append",
        default=[],
        type=lambda value: os.path.abspath(os.path.expanduser(value)),
        help="refresh selected manifest subtree without pruning other roots",
    )
    build_parser.set_defaults(handler=build)
    search_child = commands.add_parser("search")
    search_child.add_argument("--db", required=True)
    search_child.add_argument("--query", required=True)
    search_child.add_argument("--limit", type=int, default=120)
    search_child.set_defaults(handler=search)
    stats_parser = commands.add_parser("stats")
    stats_parser.add_argument("--db", required=True)
    stats_parser.set_defaults(handler=stats)
    issues_parser = commands.add_parser("issues")
    issues_parser.add_argument("--db", required=True)
    issues_parser.add_argument("--limit", type=int, default=100)
    issues_parser.set_defaults(handler=issues)
    return root


def main():
    args = parser().parse_args()
    if args.command == "build":
        os.environ.setdefault("OMP_THREAD_LIMIT", "2")
        try:
            os.nice(15)
        except (AttributeError, OSError):
            pass
    try:
        args.handler(args)
    except Exception as error:
        emit(
            done=True,
            task=args.command,
            error=str(error)[:500],
            paused=isinstance(error, InterruptedError),
            errorType=type(error).__name__,
        )
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
