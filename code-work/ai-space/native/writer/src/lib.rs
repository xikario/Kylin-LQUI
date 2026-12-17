//! SQLite writer, installed only on the build/maintenance connection. The host
//! owns the connection, the filesystem locks and the cancellation policy.
#[path = "../../src/text.rs"]
mod text;
use rusqlite::{ffi, functions::FunctionFlags, params, Connection, Error, Result};
use std::os::raw::{c_char, c_int};

/// # Safety
/// Called exclusively by SQLite's extension loader with a live connection and API table.
#[no_mangle]
pub unsafe extern "C" fn sqlite3_extension_init(
    db: *mut ffi::sqlite3,
    msg: *mut *mut c_char,
    api: *mut ffi::sqlite3_api_routines,
) -> c_int {
    Connection::extension_init2(db, msg, api, register)
}
fn register(db: Connection) -> Result<bool> {
    db.create_scalar_function(
        "aispace_write_v1",
        2,
        FunctionFlags::SQLITE_UTF8 | FunctionFlags::SQLITE_DIRECTONLY,
        |ctx| {
            // The borrowed connection never leaves the calling thread or this callback.
            let conn = unsafe { ctx.get_connection()? };
            let op = ctx.get::<String>(0)?;
            let data = ctx.get::<String>(1)?;
            dispatch(&conn, &op, &data)
        },
    )?;
    Ok(false)
}

const DELETE_FTS: &str =
    "DELETE FROM chunks_fts WHERE rowid IN (SELECT id FROM chunks WHERE document_id=?)";
const AVAILABILITY: &str = "INSERT INTO document_availability(document_id,status,absent_since)
    SELECT id,CASE WHEN path IN (SELECT path FROM seen_paths) THEN 'present' ELSE 'unseen' END,
    CASE WHEN path IN (SELECT path FROM seen_paths) THEN '' ELSE strftime('%Y-%m-%dT%H:%M:%SZ','now') END FROM documents WHERE 1
    ON CONFLICT(document_id) DO UPDATE SET status=excluded.status,
    absent_since=CASE WHEN excluded.status='present' THEN '' WHEN document_availability.status='unseen' AND document_availability.absent_since!='' THEN document_availability.absent_since ELSE excluded.absent_since END";

fn dispatch(db: &Connection, op: &str, data: &str) -> Result<i64> {
    macro_rules! args {
        ($t:ty) => {
            serde_json::from_str::<$t>(data).map_err(|_| Error::InvalidQuery)?
        };
    }
    if data.len() > 16 * 1024 * 1024 {
        return Err(Error::InvalidQuery);
    }
    match op {
        "version" => return Ok(2),
        "checkpoint" => {
            let (elapsed_ms, processed, force) = args!((u64, u64, bool));
            if force || elapsed_ms >= 5000 || (processed > 0 && processed % 50 == 0) {
                if !db.is_autocommit() {
                    db.execute_batch("COMMIT")?;
                }
                return Ok(1);
            }
            return Ok(0);
        }
        "reuse" => {
            // Signatures include source identity, parser and extraction options.
            // A changed file must be retried even after a failed extraction.
            let (prior, status, current, alternate, force, media, ocr, ocr_only) = args!((
                String,
                String,
                String,
                Option<String>,
                bool,
                bool,
                bool,
                bool
            ));
            let same_alt = alternate.as_ref() == Some(&prior);
            if force {
                return Ok(0);
            }
            if ocr_only && status == "complete" && same_alt && ocr {
                return Ok(2);
            }
            let retain = if media {
                !ocr && matches!(status.as_str(), "complete" | "partial" | "no_text")
            } else {
                status == "complete"
            };
            return Ok(i64::from(prior == current || (same_alt && retain)));
        }
        "commit" | "rollback" => {
            if !db.is_autocommit() {
                db.execute_batch(if op == "commit" { "COMMIT" } else { "ROLLBACK" })?;
            }
            return Ok(0);
        }
        "restore" => {
            db.execute_batch("ROLLBACK TO extract_document; RELEASE extract_document")?;
            return Ok(0);
        }
        "finish" => {
            let (id, hash) = args!((i64, String));
            if db.is_autocommit()
                || db.execute(
                    "UPDATE documents SET content_hash=? WHERE id=?",
                    params![hash, id],
                )? != 1
            {
                return Err(Error::InvalidQuery);
            }
            db.execute_batch("RELEASE extract_document")?;
            return Ok(0);
        }
        "chunks" if db.is_autocommit() => return Err(Error::InvalidQuery),
        _ => {}
    }
    if db.is_autocommit() {
        db.execute_batch("BEGIN IMMEDIATE")?;
    }
    match op {
        "document" => {
            let (old, path, root, name, category, suffix, mtime, size, tokens) = args!((
                Option<i64>,
                String,
                String,
                String,
                String,
                String,
                i64,
                i64,
                String
            ));
            let id = if let Some(id) = old {
                let changed = db.execute(
                    "UPDATE documents SET root=?,name=?,category=?,suffix=?,modified_ms=?,size=?
                     WHERE id=? AND path=?",
                    params![root, name, category, suffix, mtime, size, id, path],
                )?;
                if changed != 1 {
                    return Err(Error::InvalidQuery);
                }
                id
            } else {
                db.execute(
                    "INSERT INTO documents(path,root,name,category,suffix,modified_ms,size,content_hash)
                     VALUES(?,?,?,?,?,?,?,'')",
                    params![path,root,name,category,suffix,mtime,size],
                )?;
                db.last_insert_rowid()
            };
            db.execute("DELETE FROM document_names_fts WHERE rowid=?", [id])?;
            db.execute(
                "INSERT INTO document_names_fts(rowid,name,document_id) VALUES(?,?,?)",
                params![id, tokens, id],
            )?;
            db.execute_batch("SAVEPOINT extract_document")?;
            return Ok(id);
        }
        "replace_body" => {
            let id = args!(i64);
            db.execute(DELETE_FTS, [id])?;
            db.execute("DELETE FROM chunks WHERE document_id=?", [id])?;
        }
        "chunks" => {
            let (id, ordinal, name, path, rows) =
                args!((i64, i64, String, String, Vec<(String, String)>));
            if rows.len() > 32 || ordinal < 0 {
                return Err(Error::InvalidQuery);
            }
            let name = text::fts(&name);
            let path = text::fts(&path);
            let mut chunks = db.prepare(
                "INSERT INTO chunks(document_id,ordinal,locator,content) VALUES(?,?,?,?)",
            )?;
            let mut index = db.prepare(
                "INSERT INTO chunks_fts(rowid,name,path,content,locator,document_id,chunk_id)
                 VALUES(?,?,?,?,?,?,?)",
            )?;
            for (n, (locator, piece)) in rows.iter().enumerate() {
                let body = if piece.starts_with("[文档: ") {
                    piece
                        .split_once('\n')
                        .map(|(_, body)| body)
                        .unwrap_or(piece)
                } else {
                    piece
                };
                let pos = ordinal.checked_add(n as i64).ok_or(Error::InvalidQuery)?;
                chunks.execute(params![id, pos, locator, piece])?;
                let chunk = db.last_insert_rowid();
                index.execute(params![
                    chunk,
                    name,
                    path,
                    text::fts(body),
                    locator,
                    id,
                    chunk
                ])?;
            }
            return Ok(rows.len() as i64);
        }
        "state" => {
            let (id, sig, parser, status, issues, kind, chars, blocks, stamp, category, metrics) = args!(
                (i64, String, String, String, String, String, i64, i64, String, String, [i64; 4])
            );
            db.execute(
                "INSERT OR REPLACE INTO extraction_state(document_id,source_signature,parser_version,
                 status,issues_json,source_kind,indexed_chars,extracted_blocks,attempted_at)
                 VALUES(?,?,?,?,?,?,?,?,?)",
                params![id,sig,parser,status,issues,kind,chars,blocks,stamp],
            )?;
            db.execute(
                "UPDATE extraction_state SET failure_category=? WHERE document_id=?",
                params![category, id],
            )?;
            db.execute(
                "INSERT OR REPLACE INTO extraction_summary VALUES(?,?,?,?,?,?)",
                params![id, status, metrics[0], metrics[1], metrics[2], metrics[3]],
            )?;
        }
        "signature" => {
            let (sig, id) = args!((String, i64));
            db.execute(
                "UPDATE extraction_state SET source_signature=? WHERE document_id=?",
                params![sig, id],
            )?;
        }
        "retry" => {
            db.execute(
                "DELETE FROM ignored_documents WHERE document_id=?",
                [args!(i64)],
            )?;
        }
        "clear_seen" => {
            db.execute("DELETE FROM seen_paths", [])?;
        }
        "seen" => {
            let paths = args!(Vec<String>);
            if paths.len() > 512 {
                return Err(Error::InvalidQuery);
            }
            let mut stmt = db.prepare("INSERT OR IGNORE INTO seen_paths(path) VALUES(?)")?;
            for path in paths {
                stmt.execute([path])?;
            }
        }
        "availability" => {
            db.execute(AVAILABILITY, [])?;
        }
        "mark" => {
            let (id, present) = args!((i64, bool));
            db.execute("INSERT INTO document_availability(document_id,status,absent_since) VALUES(?1,?2,CASE WHEN ?2='unseen' THEN strftime('%Y-%m-%dT%H:%M:%SZ','now') ELSE '' END)
                ON CONFLICT(document_id) DO UPDATE SET status=excluded.status, absent_since=CASE WHEN excluded.status='present' THEN '' WHEN document_availability.status='unseen' AND document_availability.absent_since!='' THEN document_availability.absent_since ELSE excluded.absent_since END",params![id,if present {"present"} else {"unseen"}])?;
        }
        "remove" => {
            let ids = args!(Vec<i64>);
            if ids.len() > 200 {
                return Err(Error::InvalidQuery);
            }
            let mut fts = db.prepare(DELETE_FTS)?;
            let mut names = db.prepare("DELETE FROM document_names_fts WHERE rowid=?")?;
            let mut docs = db.prepare("DELETE FROM documents WHERE id=?")?;
            for id in ids {
                fts.execute([id])?;
                names.execute([id])?;
                docs.execute([id])?;
            }
        }
        "orphans" => {
            let n = db.execute(
                "DELETE FROM chunks_fts WHERE rowid IN (SELECT f.rowid FROM chunks_fts f
                 LEFT JOIN chunks c ON c.id=f.chunk_id WHERE c.id IS NULL OR c.document_id != f.document_id)",
                [],
            )?;
            db.execute(
                "INSERT OR REPLACE INTO meta VALUES('fts_orphans_checked_v1','1')",
                [],
            )?;
            return Ok(n as i64);
        }
        "invalidate" => {
            db.execute("DELETE FROM meta WHERE key='fts_optimized_at'", [])?;
        }
        "names" => {
            db.execute(
                "INSERT INTO document_names_fts(document_names_fts) VALUES('optimize')",
                [],
            )?;
        }
        "merge" => {
            let pages = args!(i64);
            if !(1..=2000).contains(&pages) {
                return Err(Error::InvalidQuery);
            }
            db.execute(
                "INSERT INTO chunks_fts(chunks_fts,rank) VALUES('merge',?)",
                [-pages],
            )?;
        }
        "optimized" => {
            db.execute(
                "INSERT OR REPLACE INTO meta(key,value) VALUES('fts_optimized_at',?)",
                [args!(String)],
            )?;
        }
        _ => return Err(Error::InvalidQuery),
    }
    Ok(0)
}
