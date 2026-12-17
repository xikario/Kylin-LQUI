//! Bounded worker. SQLite is opened read-only for local search.
mod cache;
mod extract;
mod legacy;
mod office;
mod process;
mod scheduler;
mod search;
mod services;
use rayon::prelude::*;
use serde_json::{json, Value};
use sha2::{Digest, Sha256};
use std::io::{self, BufRead, Write};

const MAX_FRAME: u64 = 16 * 1024 * 1024;
mod text;
use text::{fts, han, space};
fn compact(text: &str, limit: usize) -> String {
    let mut out = String::with_capacity(text.len().min(limit));
    let mut lines = 0;
    for c in text.chars() {
        let c = match c {
            '\0' | '\t' | '\r' | '\x0b' | '\x0c' => ' ',
            _ => c,
        };
        if c == '\n' {
            lines += 1;
        } else {
            lines = 0;
        }
        if lines > 2 || (c == ' ' && out.ends_with(' ')) {
            continue;
        }
        out.push(c);
    }
    out.trim_matches(space).chars().take(limit).collect()
}
fn chunks(text: &str, target: usize, overlap: usize) -> Vec<String> {
    let text = text.replace('\0', " ");
    let chars: Vec<_> = text.trim_matches(space).chars().collect();
    let target = target.max(300);
    let overlap = overlap.min(target / 3);
    let mut result = vec![];
    let mut start = 0;
    while start < chars.len() {
        let mut end = chars.len().min(start.saturating_add(target));
        if end < chars.len() {
            let floor = start + (target as f64 * 0.65) as usize;
            for i in (floor..end).rev() {
                if matches!(chars[i], '\n' | '。' | '！' | '？')
                    || (chars[i] == '.' && i + 1 < end && chars[i + 1] == ' ')
                {
                    end = i + 1;
                    break;
                }
            }
        }
        let piece: String = chars[start..end].iter().collect();
        let piece = piece.trim_matches(space);
        if !piece.is_empty() {
            result.push(piece.to_owned());
        }
        if end == chars.len() {
            break;
        }
        start = (start + 1).max(end.saturating_sub(overlap));
    }
    result
}
fn query(text: &str) -> Value {
    let mut segments = Vec::new();
    let mut token = String::new();
    let mut last = 0;
    for c in text.chars().chain(std::iter::once(' ')) {
        let kind = if han(c) {
            1
        } else if c.is_ascii_alphanumeric() || "_.-".contains(c) {
            2
        } else {
            0
        };
        if kind != last && !token.is_empty() {
            segments.push(std::mem::take(&mut token));
            if segments.len() == 12 {
                break;
            }
        }
        if kind != 0 {
            token.push(c);
        }
        last = kind;
    }
    let phrases: Vec<_> = segments
        .iter()
        .map(|s| {
            if s.starts_with(han) {
                fts(s)
            } else {
                s.split(['.', '-'])
                    .filter(|v| !v.is_empty())
                    .collect::<Vec<_>>()
                    .join(" ")
                    .to_ascii_lowercase()
            }
        })
        .filter(|s| !s.is_empty())
        .collect();
    json!([segments, phrases])
}
fn scan(path: &str) -> Option<Value> {
    let mut rows = vec![];
    let mut size = 0;
    for entry in std::fs::read_dir(path).ok()? {
        let entry = entry.ok()?;
        let name = entry.file_name().into_string().ok()?;
        if name.starts_with('.') {
            continue;
        }
        let kind = entry.file_type().ok()?;
        // The Python policy owns symlink resolution, exclusions and recursion.
        if kind.is_symlink() {
            return None;
        }
        size += name.len() + 16;
        if size > 4 * 1024 * 1024 || rows.len() >= 65536 {
            return None;
        }
        rows.push((name, kind.is_dir()));
    }
    Some(json!(rows))
}
fn handle(req: &Value, pages: &mut cache::Cache) -> Option<Value> {
    let args = &req[1];
    match req[0].as_str()? {
        "ping" => Some(json!(1)),
        "capabilities" => Some(json!(2)),
        "preview" => extract::preview(args),
        "small_text" => extract::small(args),
        "cache_write" => Some(pages.save(args)),
        "cache_read" => cache::read(args),
        "hash_file" => services::hash(args.as_str()?),
        "biff_row" => office::biff_row(args),
        "cloud" => services::cloud(args),
        "quota" => services::quota(args),
        "present" => services::present(args),
        "fusion" => services::fusion(args),
        "schedule" => scheduler::schedule(args),
        "recover" => scheduler::recover(args),
        "scan" => scan(args.as_str()?),
        "search" => search::execute(args),
        "query" => Some(query(args.as_str()?)),
        "signature" => Some(json!(format!(
            "{:x}",
            Sha256::digest(args.as_str()?.as_bytes())
        ))),
        "compact" => Some(json!(compact(args.as_str()?, req[2].as_u64()? as usize))),
        "split" => Some(json!(chunks(
            args.as_str()?,
            req[2].as_u64()? as usize,
            req[3].as_u64()? as usize
        ))),
        "fts" => {
            let items = args.as_array()?;
            if items.len() > 512 {
                return None;
            }
            let output: Option<Vec<_>> = items.par_iter().map(|v| v.as_str().map(fts)).collect();
            Some(json!(output?))
        }
        _ => None,
    }
}
fn main() -> io::Result<()> {
    match std::env::args_os()
        .nth(1)
        .as_deref()
        .and_then(|v| v.to_str())
    {
        Some("--extract") => return extract::stream(),
        Some("--stage") => return process::stage(),
        Some("--tool") => {
            process::tool();
            return Ok(());
        }
        _ => {}
    }
    let mut pages = cache::Cache::default();
    use std::io::Read;
    let threads = std::env::var("AI_SPACE_RUST_THREADS")
        .ok()
        .and_then(|v| v.parse::<usize>().ok())
        .unwrap_or(2)
        .clamp(1, 4);
    rayon::ThreadPoolBuilder::new()
        .num_threads(threads)
        .build_global()
        .unwrap();
    let mut input = io::stdin().lock();
    let mut output = io::stdout().lock();
    let mut line = Vec::new();
    loop {
        line.clear();
        let n = input
            .by_ref()
            .take(MAX_FRAME + 1)
            .read_until(b'\n', &mut line)?;
        if n == 0 || n as u64 > MAX_FRAME || line.last() != Some(&b'\n') {
            break;
        }
        let result = serde_json::from_slice::<Value>(&line)
            .ok()
            .and_then(|v| handle(&v, &mut pages));
        let response = serde_json::to_vec(&result)?;
        if response.len() as u64 >= MAX_FRAME {
            output.write_all(b"null")?;
        } else {
            output.write_all(&response)?;
        }
        output.write_all(b"\n")?;
        output.flush()?;
    }
    Ok(())
}
