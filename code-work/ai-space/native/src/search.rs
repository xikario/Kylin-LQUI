//! Snapshot-scoped search. Only fixed queries are accepted, never caller SQL.
use rusqlite::{
    limits::Limit, params_from_iter, Connection, Error, ErrorCode, OpenFlags, OptionalExtension,
    Result, Row,
};
use serde_json::{json, Value};
use std::{
    collections::HashSet,
    path::Path,
    time::{Duration, Instant},
};

const CAP: usize = 4096;
const RANKED: &str = "SELECT chunk_id,document_id,rank FROM chunks_fts WHERE chunks_fts MATCH ? AND rank MATCH 'bm25(8.0,3.0,1.0)' ORDER BY rank LIMIT ?";
const BODY: &str = "SELECT d.id,substr(d.path,1,32768),substr(d.name,1,4096),substr(d.category,1,128),d.modified_ms,d.size,
    c.ordinal,substr(c.locator,1,4096),substr(c.content,1,32768),e.status,d.content_hash
    FROM chunks c JOIN documents d ON d.id=c.document_id
    LEFT JOIN extraction_state e ON e.document_id=d.id WHERE c.id=?";
const TITLE: &str = "SELECT d.id,substr(d.path,1,32768),substr(d.name,1,4096),substr(d.category,1,128),d.modified_ms,d.size,
    (SELECT id FROM chunks WHERE document_id=d.id ORDER BY ordinal LIMIT 1),e.status,d.content_hash
    FROM documents d LEFT JOIN extraction_state e ON e.document_id=d.id WHERE ";

fn has_table(db: &Connection, table: &str) -> Result<bool> {
    db.query_row(
        "SELECT EXISTS (SELECT 1 FROM sqlite_master WHERE name=?)",
        [table],
        |r| r.get(0),
    )
}

fn metadata(row: &Row) -> Result<Vec<Value>> {
    Ok(vec![
        json!(row.get::<_, i64>(0)?),
        json!(row.get::<_, String>(1)?),
        json!(row.get::<_, String>(2)?),
        json!(row.get::<_, String>(3)?),
        json!(row.get::<_, i64>(4)?),
        json!(row.get::<_, i64>(5)?),
    ])
}

fn expression(terms: &[String], op: &str) -> String {
    terms
        .iter()
        .map(|s| format!("\"{s}\""))
        .collect::<Vec<_>>()
        .join(op)
}

#[derive(Default)]
struct Matches {
    titles: Vec<Vec<Value>>,
    bodies: Vec<Vec<Value>>,
    seen: HashSet<i64>,
    hits: usize,
    relaxed: bool,
    grams: Vec<String>,
    bytes: usize,
}

impl Matches {
    fn push(
        &mut self,
        db: &Connection,
        availability: bool,
        id: i64,
        mut row: Vec<Value>,
        title: bool,
    ) -> Result<()> {
        let status: Option<String> = if availability {
            db.query_row(
                "SELECT status FROM document_availability WHERE document_id=?",
                [id],
                |r| r.get(0),
            )
            .optional()?
        } else {
            None
        };
        row.push(json!(status.as_deref().unwrap_or("unknown")));
        self.bytes += row
            .iter()
            .filter_map(Value::as_str)
            .map(str::len)
            .sum::<usize>();
        if self.bytes > 12 * 1024 * 1024 {
            return Err(Error::InvalidQuery);
        }
        self.seen.insert(id);
        if title {
            self.titles.push(row)
        } else {
            self.bodies.push(row)
        }
        Ok(())
    }

    fn titles(
        &mut self,
        db: &Connection,
        availability: bool,
        terms: &[String],
        limit: usize,
    ) -> Result<()> {
        let mut args: Vec<String> = terms.iter().map(|s| s.to_ascii_lowercase()).collect();
        let mut sql = TITLE.to_owned();
        if has_table(db, "document_names_fts")? {
            let words: Vec<_> = args
                .iter()
                .map(|s| {
                    s.chars()
                        .filter(|c| c.is_alphanumeric())
                        .map(|c| c.to_string())
                        .collect::<Vec<_>>()
                        .join(" ")
                })
                .filter(|s| !s.is_empty())
                .collect();
            if !words.is_empty() {
                sql.push_str("d.id IN (SELECT rowid FROM document_names_fts WHERE document_names_fts MATCH ?) AND ");
                args.insert(0, expression(&words, " AND "));
            }
        }
        sql.push_str(&vec!["instr(lower(d.name),?)>0"; terms.len()].join(" AND "));
        sql.push_str(" LIMIT ?");
        args.push(limit.to_string());
        let mut stmt = db.prepare(&sql)?;
        let mut rows = stmt.query(params_from_iter(args))?;
        while let Some(row) = rows.next()? {
            let mut values = metadata(row)?;
            values.extend([
                json!(row.get::<_, Option<i64>>(6)?),
                json!(row.get::<_, Option<String>>(7)?),
                json!(row.get::<_, String>(8)?),
            ]);
            self.push(db, availability, row.get(0)?, values, true)?;
        }
        Ok(())
    }

    fn ranked(
        &mut self,
        db: &Connection,
        availability: bool,
        query: &str,
        limit: usize,
        end: Instant,
    ) -> Result<()> {
        let mut ranked = db.prepare(RANKED)?;
        let mut rows = ranked.query(rusqlite::params![query, CAP])?;
        let mut detail = db.prepare(BODY)?;
        while let Some(hit) = rows.next()? {
            if Instant::now() >= end {
                return Err(Error::InvalidQuery);
            }
            self.hits += 1;
            let id = hit.get::<_, i64>(1)?;
            if self.seen.contains(&id) {
                continue;
            }
            let chunk = hit.get::<_, i64>(0)?;
            let mut details = detail.query([chunk])?;
            let Some(row) = details.next()? else { continue };
            if row.get::<_, i64>(0)? != id {
                continue;
            }
            let mut values = metadata(row)?;
            let content = row.get::<_, String>(8)?;
            if !self.grams.is_empty() {
                // Bigrams contain Han only. Python retains Unicode case folding for all displayed snippets.
                let haystack: String = values[2]
                    .as_str()
                    .unwrap_or_default()
                    .chars()
                    .chain(content.chars())
                    .filter(|c| !super::space(*c))
                    .collect();
                if self
                    .grams
                    .iter()
                    .filter(|g| haystack.contains(g.as_str()))
                    .count()
                    < 2.max(self.grams.len().div_ceil(2))
                {
                    continue;
                }
            }
            values.extend([
                json!(row.get::<_, i64>(6)?),
                json!(row.get::<_, String>(7)?),
                Value::String(content),
                json!(row.get::<_, Option<String>>(9)?),
                json!(row.get::<_, String>(10)?),
                json!(chunk),
            ]);
            self.push(db, availability, id, values, false)?;
            if self.titles.len() + self.bodies.len() >= limit {
                break;
            }
        }
        Ok(())
    }
}

pub fn execute(req: &Value) -> Option<Value> {
    let path = Path::new(req["path"].as_str()?);
    let text = req["query"].as_str()?;
    let limit = req["limit"].as_u64()? as usize;
    let body_only = req["body_only"].as_bool()?;
    let budget = req["budget_ms"].as_u64()?;
    if !path.is_absolute()
        || !path.is_file()
        || !(1..=200).contains(&limit)
        || text.chars().count() > 1000
        || !(1..=30000).contains(&budget)
    {
        return None;
    }
    let end = Instant::now() + Duration::from_millis(budget);
    let (terms, phrases): (Vec<String>, Vec<String>) =
        serde_json::from_value(super::query(text)).ok()?;
    if phrases.is_empty() {
        return None;
    }
    let db = Connection::open_with_flags(
        path,
        OpenFlags::SQLITE_OPEN_READ_ONLY | OpenFlags::SQLITE_OPEN_NO_MUTEX,
    )
    .ok()?;
    db.busy_timeout(Duration::from_millis(budget.min(100)))
        .ok()?;
    db.set_limit(Limit::SQLITE_LIMIT_LENGTH, 16 * 1024 * 1024);
    db.progress_handler(1000, Some(move || Instant::now() >= end));
    db.execute_batch(
        "PRAGMA query_only=ON; PRAGMA trusted_schema=OFF; PRAGMA cache_size=-8192; PRAGMA mmap_size=268435456; BEGIN",
    )
    .ok()?;
    // Take the manifest, validation fields, and hits from the same read transaction.
    let valid:bool = db.query_row(
        "SELECT count(*)=5 FROM sqlite_master WHERE type='table' AND name IN ('documents','chunks','chunks_fts','meta','extraction_state')",
        [], |r| r.get(0)).ok()?;
    if !valid {
        return None;
    }
    let version: String = db
        .query_row(
            "SELECT value FROM meta WHERE key='schema_version' LIMIT 1",
            [],
            |r| r.get(0),
        )
        .ok()?;
    if version != "2" {
        return None;
    }
    let app_id: i64 = db
        .query_row("PRAGMA application_id", [], |r| r.get(0))
        .ok()?;
    let identity = if app_id == 0x41494B42 {
        let raw: String = db
            .query_row(
                "SELECT json FROM aikb_manifest WHERE id=1 AND length(json)<=65536",
                [],
                |r| r.get(0),
            )
            .ok()?;
        json!({"manifest":raw})
    } else {
        let id: Option<String> = db
            .query_row(
                "SELECT value FROM meta WHERE key='library_id' LIMIT 1",
                [],
                |r| r.get(0),
            )
            .optional()
            .ok()?;
        json!({"legacy_id":id})
    };
    let availability = has_table(&db, "document_availability").ok()?;
    let mut out = Matches::default();
    let mut body_searched = false;
    let result = (|| -> Result<()> {
        if !body_only {
            out.titles(&db, availability, &terms, limit)?;
        }
        if out.titles.len() >= limit {
            return Ok(());
        }
        body_searched = true;
        out.ranked(
            &db,
            availability,
            &expression(&phrases, " AND "),
            limit,
            end,
        )?;
        if out.hits == 0 {
            let fallback = if phrases.len() > 1 {
                expression(&phrases, " OR ")
            } else if terms[0].chars().all(super::han) && terms[0].chars().count() > 2 {
                let mut unique = HashSet::new();
                out.grams = terms[0]
                    .chars()
                    .collect::<Vec<_>>()
                    .windows(2)
                    .map(|w| w.iter().collect::<String>())
                    .filter(|g| unique.insert(g.clone()))
                    .take(40)
                    .collect();
                expression(
                    &out.grams.iter().map(|g| super::fts(g)).collect::<Vec<_>>(),
                    " OR ",
                )
            } else {
                return Ok(());
            };
            out.relaxed = true;
            out.ranked(&db, availability, &fallback, limit, end)?;
        }
        Ok(())
    })();
    let timed_out = match result {
        Ok(()) => false,
        Err(error)
            if error.sqlite_error_code() == Some(ErrorCode::OperationInterrupted)
                || Instant::now() >= end =>
        {
            true
        }
        Err(_) => return None,
    };
    Some(json!({
        "identity": identity, "titles": out.titles, "bodies": out.bodies, "relaxed": out.relaxed,
        "grams": out.grams, "body_searched": body_searched,
        "timed_out": timed_out, "capped": out.hits >= CAP,
    }))
}
