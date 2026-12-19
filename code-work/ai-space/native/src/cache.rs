//! SQLite coordinates eviction with old clients. Reconcile once per directory
//! and again after any error between file replacement and ledger commit.
use crate::extract::{regular, Result};
use rusqlite::{Connection, TransactionBehavior};
use serde_json::{json, Value};
use std::{
    fs,
    io::{Read, Write},
    os::unix::{
        fs::{DirBuilderExt, MetadataExt},
        io::AsRawFd,
    },
    path::{Path, PathBuf},
    time::Duration,
};
const MAX: u64 = 2 * 1024 * 1024;
fn name_ok(s: &str) -> bool {
    s.len() == 68
        && s.ends_with(".txt")
        && s.bytes()
            .take(64)
            .all(|v| v.is_ascii_digit() || matches!(v, b'a'..=b'f'))
}
fn target(args: &Value) -> Result<&Path> {
    let p = Path::new(args["path"].as_str().ok_or("path")?);
    if !p.is_absolute() || !p.file_name().and_then(|x| x.to_str()).is_some_and(name_ok) {
        return Err("invalid cache path".into());
    }
    Ok(p)
}
pub fn read(args: &Value) -> Option<Value> {
    let path = target(args).ok()?;
    let mut text = String::new();
    let f = regular(path.to_str()?).ok()?;
    if f.metadata().ok()?.len() > MAX {
        return None;
    }
    f.take(MAX + 1).read_to_string(&mut text).ok()?;
    if text.len() as u64 > MAX {
        return None;
    }
    Some(json!(text))
}
fn remove_stale(p: &Path) {
    let Ok(f) = regular(p.to_str().unwrap_or_default()) else {
        return;
    };
    if unsafe { libc::flock(f.as_raw_fd(), libc::LOCK_EX | libc::LOCK_NB) } != 0 {
        return;
    }
    if let (Ok(a), Ok(b)) = (f.metadata(), p.symlink_metadata()) {
        if a.uid() == unsafe { libc::geteuid() } && (a.dev(), a.ino()) == (b.dev(), b.ino()) {
            let _ = fs::remove_file(p);
        }
    }
}
fn open(dir: &Path) -> Result<Connection> {
    fs::DirBuilder::new()
        .recursive(true)
        .mode(0o700)
        .create(dir)?;
    let ledger = dir.join(".pages.sqlite");
    if ledger.is_symlink() || dir.is_symlink() {
        return Err("unsafe cache".into());
    }
    let mut db = Connection::open(ledger)?;
    db.busy_timeout(Duration::from_millis(200))?;
    let tx = db.transaction_with_behavior(TransactionBehavior::Immediate)?;
    tx.execute_batch("PRAGMA trusted_schema=OFF; CREATE TABLE IF NOT EXISTS pages(name TEXT PRIMARY KEY,size INTEGER NOT NULL,modified INTEGER NOT NULL);CREATE INDEX IF NOT EXISTS pages_oldest ON pages(modified,name);CREATE TABLE IF NOT EXISTS counters(id INTEGER PRIMARY KEY,total INTEGER NOT NULL,entries INTEGER NOT NULL DEFAULT 0);DELETE FROM pages;")?;
    if !tx.query_row(
        "SELECT EXISTS(SELECT 1 FROM pragma_table_info('counters') WHERE name='entries')",
        [],
        |r| r.get::<_, bool>(0),
    )? {
        tx.execute_batch("ALTER TABLE counters ADD COLUMN entries INTEGER NOT NULL DEFAULT 0")?;
    }
    {
        let mut put = tx.prepare("INSERT INTO pages VALUES(?,?,?)")?;
        for entry in fs::read_dir(dir)? {
            let e = entry?;
            let name = e.file_name();
            let Some(name) = name.to_str() else { continue };
            if name.strip_prefix(".page-").is_some_and(|s| {
                s.len() == 8 && s.bytes().all(|v| v.is_ascii_alphanumeric() || v == b'_')
            }) {
                remove_stale(&e.path());
                continue;
            }
            if name_ok(name) && e.file_type()?.is_file() {
                let m = e.metadata()?;
                put.execute((
                    name,
                    m.len(),
                    m.mtime()
                        .saturating_mul(1000000000)
                        .saturating_add(m.mtime_nsec()),
                ))?;
            }
        }
    }
    tx.execute_batch(
        "INSERT OR REPLACE INTO counters SELECT 1,coalesce(sum(size),0),count(*) FROM pages",
    )?;
    tx.commit()?;
    Ok(db)
}
#[derive(Default)]
pub struct Cache(std::collections::HashMap<PathBuf, Connection>);
impl Cache {
    pub fn save(&mut self, args: &Value) -> Value {
        match self.write(args) {
            Ok(()) => json!(true),
            Err(e) => {
                self.0.clear();
                json!({"error":e.to_string()})
            }
        }
    }
    fn write(&mut self, args: &Value) -> Result<()> {
        let path = target(args)?;
        let dir = path.parent().ok_or("directory")?;
        let name = path.file_name().unwrap().to_str().unwrap();
        let text = args["text"].as_str().ok_or("text")?;
        let size = text.len() as u64;
        let limit = args["limit"].as_u64().ok_or("limit")?;
        let pages = args["pages"].as_u64().ok_or("pages")?;
        if size > MAX || size > limit || pages == 0 {
            return Err("cache page exceeds budget".into());
        }
        if !self.0.contains_key(dir) {
            if self.0.len() >= 4 {
                self.0.clear();
            }
            self.0.insert(dir.into(), open(dir)?);
        }
        let tx = self
            .0
            .get_mut(dir)
            .unwrap()
            .transaction_with_behavior(TransactionBehavior::Immediate)?;
        let mut file = tempfile::Builder::new()
            .prefix(".page-")
            .rand_bytes(8)
            .tempfile_in(dir)?;
        if unsafe { libc::flock(file.as_raw_fd(), libc::LOCK_EX) } != 0 {
            return Err(std::io::Error::last_os_error().into());
        }
        file.write_all(text.as_bytes())?;
        file.as_file().sync_all()?;
        let (mut total, mut count): (u64, u64) =
            tx.query_row("SELECT total,entries FROM counters WHERE id=1", [], |r| {
                Ok((r.get(0)?, r.get(1)?))
            })?;
        use rusqlite::OptionalExtension;
        let old: Option<u64> = tx
            .query_row("SELECT size FROM pages WHERE name=?", [name], |r| r.get(0))
            .optional()?;
        if let Some(v) = old {
            total = total.checked_sub(v).ok_or("ledger size")?;
            count = count.checked_sub(1).ok_or("ledger count")?;
            tx.execute("DELETE FROM pages WHERE name=?", [name])?;
        }
        while total.saturating_add(size) > limit || count >= pages {
            let (key, len): (String, u64) = tx.query_row(
                "SELECT name,size FROM pages ORDER BY modified,name LIMIT 1",
                [],
                |r| Ok((r.get(0)?, r.get(1)?)),
            )?;
            if !name_ok(&key) {
                return Err("invalid ledger entry".into());
            }
            if let Err(e) = fs::remove_file(dir.join(&key)) {
                if e.kind() != std::io::ErrorKind::NotFound {
                    return Err(e.into());
                }
            }
            tx.execute("DELETE FROM pages WHERE name=?", [key])?;
            total = total.checked_sub(len).ok_or("ledger size")?;
            count = count.checked_sub(1).ok_or("ledger count")?;
        }
        let saved = file.persist(path)?;
        let m = saved.metadata()?;
        tx.execute(
            "INSERT INTO pages VALUES(?,?,?)",
            (
                name,
                size,
                m.mtime()
                    .saturating_mul(1_000_000_000)
                    .saturating_add(m.mtime_nsec()),
            ),
        )?;
        tx.execute(
            "UPDATE counters SET total=?,entries=? WHERE id=1",
            (total + size, count + 1),
        )?;
        tx.commit()?;
        Ok(())
    }
}
