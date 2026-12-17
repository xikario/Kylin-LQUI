"""Optional, connection-local Rust operations for writable personal libraries."""
import json
import os
from pathlib import Path
import sqlite3


EXTENSION = Path(__file__).resolve().with_name("libai_space_writer.so")


def load(db):
    """Choose once, before writing. Never retry a partially executed mutation."""
    if (
        os.environ.get("AI_SPACE_BACKEND") == "python"
        or not EXTENSION.is_file()
        or sqlite3.sqlite_version_info < (3, 31, 0)
    ):
        return None
    if (
        db.execute("PRAGMA application_id").fetchone()[0] == 0x41494B42
        or db.execute("PRAGMA query_only").fetchone()[0]
        or not db.execute("PRAGMA foreign_keys").fetchone()[0]
    ):
        raise ValueError("Rust writer requires a writable personal library with foreign keys")
    try:
        db.enable_load_extension(True)
    except (AttributeError, sqlite3.Error):
        return None
    try:
        db.load_extension(str(EXTENSION))
    except (sqlite3.Error, OSError):
        return None
    finally:
        # Never keep a connection open with extension loading enabled.
        db.enable_load_extension(False)

    def write(operation, payload=None):
        data = json.dumps(payload, ensure_ascii=False, separators=(",", ":"))
        return db.execute("SELECT aispace_write_v1(?,?)", (operation, data)).fetchone()[0]

    try:
        return write if write("version") == 2 else None
    except sqlite3.Error:
        return None


def commit(db, write):
    if write:
        write("commit")
    else:
        db.commit()


def invalidate(db, write):
    if write:
        write("invalidate")
    else:
        db.execute("DELETE FROM meta WHERE key='fts_optimized_at'")


def batches(items, limit):
    batch = []
    for item in items:
        batch.append(item)
        if len(batch) == limit:
            yield batch
            batch = []
    if batch:
        yield batch


def reuse(write, state, current, alternate, force, media, ocr, ocr_only):
    """0 extracts, 1 counts a reused document, 2 skips completed text in an OCR pass."""
    if not state:
        return 0
    prior, status = state[:2]
    if write:
        return write("reuse", (prior, status, current, alternate, force, media, ocr, ocr_only))
    if force:
        return 0
    if ocr_only and ocr and status == "complete" and prior == alternate:
        return 2
    retain = (
        (not ocr and status in ("complete", "partial", "no_text"))
        if media
        else status == "complete"
    )
    return int(prior == current or (prior == alternate and retain))
