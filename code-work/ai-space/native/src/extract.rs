//! Isolated streaming document decoder. One record per block; the consumer
//! may close the pipe at any time (preview / character budget / cancellation).
use crate::space;
use serde_json::{json, Value};
use std::{
    collections::VecDeque,
    fs::{File, OpenOptions},
    io::{self, BufRead, BufReader, Read, Write},
    os::unix::fs::OpenOptionsExt,
};
pub type Result<T> = std::result::Result<T, Box<dyn std::error::Error>>;
pub fn regular(path: &str) -> Result<File> {
    let f = OpenOptions::new()
        .read(true)
        .custom_flags(libc::O_NOFOLLOW | libc::O_NONBLOCK)
        .open(path)?;
    if !f.metadata()?.is_file() {
        return Err("non_regular_source".into());
    }
    Ok(f)
}
pub struct Output {
    writer: Box<dyn Write>,
    rows: Option<Vec<Value>>,
    remaining: usize,
    batch: String,
    pairs: usize,
    group: bool,
}
impl Output {
    fn record(&mut self, row: Value) -> Result<()> {
        if let Some(rows) = &mut self.rows {
            if rows.len() >= 8192 {
                return Err("stream required".into());
            }
            rows.push(row);
            return Ok(());
        }
        let bytes = serde_json::to_vec(&row)?;
        if bytes.len() >= crate::MAX_FRAME as usize {
            return Err("block_limit".into());
        }
        self.writer.write_all(&bytes)?;
        self.writer.write_all(b"\n")?;
        Ok(())
    }
    // Short lines would otherwise require one JSON object per line. Text has
    // already had NULs removed; two NUL-terminated fields form a record.
    fn flush_blocks(&mut self) -> Result<()> {
        if self.pairs != 0 {
            let fields = std::mem::take(&mut self.batch);
            self.pairs = 0;
            self.record(json!(["blocks", fields]))?;
        }
        Ok(())
    }
    pub fn issue(&mut self, msg: impl AsRef<str>) -> Result<()> {
        self.flush_blocks()?;
        self.record(json!(["partial", msg.as_ref()]))
    }
    pub fn block(&mut self, loc: impl AsRef<str>, text: impl AsRef<str>) -> Result<()> {
        let value = text.as_ref().replace('\0', " ");
        let value = value.trim_matches(space);
        if value.is_empty() {
            return Ok(());
        }
        let end = value.char_indices().nth(self.remaining).map(|v| v.0);
        let s = &value[..end.unwrap_or(value.len())];
        if !s.is_empty() {
            let loc = loc.as_ref();
            if loc.contains('\0') {
                return Err("invalid locator".into());
            }
            if self.group && loc.len() + s.len() < 65536 {
                self.batch.push_str(loc);
                self.batch.push('\0');
                self.batch.push_str(s);
                self.batch.push('\0');
                self.pairs += 1;
                if self.pairs >= 256 || self.batch.len() >= 65536 {
                    self.flush_blocks()?;
                }
            } else {
                self.flush_blocks()?;
                self.record(json!(["block", loc, s]))?;
            }
            self.remaining -= s.chars().count();
        }
        if end.is_some() {
            return Err("document_text_limit".into());
        }
        Ok(())
    }
}
// The caller selects the encoding using the same binary-content policy as previews.
// iconv handles the system GB18030 tables without loading the input into memory.
struct Decoder(libc::iconv_t);
impl Drop for Decoder {
    fn drop(&mut self) {
        unsafe {
            libc::iconv_close(self.0);
        }
    }
}
pub(crate) fn decode(
    mut reader: impl Read,
    encoding: &str,
    truncated_input: bool,
    mut push: impl FnMut(&str) -> Result<()>,
) -> Result<()> {
    // Reuse bounded buffers across all chunks of this stream.
    let enc = std::ffi::CString::new(encoding)?;
    let handle = unsafe { libc::iconv_open(c"UTF-8".as_ptr(), enc.as_ptr()) };
    if handle as isize == -1 {
        return Err("unsupported encoding".into());
    }
    let decoder = Decoder(handle);
    let mut input = vec![0u8; 65536];
    let mut output = vec![0u8; 262144];
    let mut left = 0;
    loop {
        let n = reader.read(&mut input[left..])?;
        left += n;
        if left == 0 {
            break;
        }
        let mut src = input.as_mut_ptr().cast();
        let mut dst = output.as_mut_ptr().cast();
        let mut free = output.len();
        // Both slices stay alive, and iconv is given exactly their available byte counts.
        let res = unsafe { libc::iconv(decoder.0, &mut src, &mut left, &mut dst, &mut free) };
        let err = io::Error::last_os_error();
        push(std::str::from_utf8(&output[..output.len() - free])?)?;
        if res == usize::MAX {
            match err.raw_os_error() {
                Some(libc::EINVAL) if n != 0 && left < 16 => {}
                Some(libc::EINVAL) if truncated_input && n == 0 && left < 16 => break,
                Some(libc::E2BIG) => {}
                _ => return Err("invalid encoding".into()),
            }
        }
        if left > 0 {
            let offset = src as usize - input.as_ptr() as usize;
            input.copy_within(offset..offset + left, 0);
        }
    }
    Ok(())
}
struct Lines<'a> {
    out: &'a mut Output,
    summary: bool,
    tail: VecDeque<(usize, String)>,
    following: usize,
    last: usize,
    no: usize,
}
impl Lines<'_> {
    fn line(&mut self, value: String) -> Result<()> {
        let no = self.no;
        if value.ends_with('\n') {
            self.no += 1
        }
        if value.contains('\u{fffd}') {
            self.out.issue("decode_errors_replaced")?
        }
        if !self.summary {
            return self.out.block(format!("行 {no}"), value);
        }
        let lower = value.to_ascii_lowercase();
        let error = ["error", "fail", "warn", "exception"]
            .iter()
            .any(|e| lower.contains(e));
        if error {
            for (i, s) in self.tail.iter().skip(self.tail.len().saturating_sub(3)) {
                if *i > self.last {
                    self.out.block(format!("日志行 {i}（筛选摘要）"), s)?;
                    self.last = *i;
                }
            }
            self.following = 3;
        }
        if no <= 100 || self.following > 0 {
            if no > self.last {
                self.out.block(format!("日志行 {no}（筛选摘要）"), &value)?;
                self.last = no;
            }
            self.following = self.following.saturating_sub(1);
        }
        if self.tail.len() == 100 {
            self.tail.pop_front();
        }
        self.tail.push_back((no, value));
        Ok(())
    }
}
fn reader(file: &mut File, enc: &str) -> Result<(BufReader<File>, &'static str, usize)> {
    let mut r = BufReader::new(file.try_clone()?);
    let sample = r.fill_buf()?;
    let (encoding, bom) = match enc {
        "utf-8-sig" => (
            "UTF-8",
            if sample.starts_with(b"\xef\xbb\xbf") {
                3
            } else {
                0
            },
        ),
        "utf-32" => (
            if sample.starts_with(b"\xff\xfe") {
                "UTF-32LE"
            } else {
                "UTF-32BE"
            },
            4,
        ),
        "utf-16" => (
            if sample.starts_with(b"\xff\xfe") {
                "UTF-16LE"
            } else {
                "UTF-16BE"
            },
            2,
        ),
        "utf-16-le" => ("UTF-16LE", 0),
        "utf-16-be" => ("UTF-16BE", 0),
        "gb18030" => ("GB18030", 0),
        _ => return Err("encoding".into()),
    };
    r.consume(bom);
    Ok((r, encoding, bom))
}
pub fn preview(args: &Value) -> Option<Value> {
    let mut file = regular(args["path"].as_str()?).ok()?;
    let limit = args["limit"].as_u64()? as usize;
    if limit > 1048576 {
        return None;
    }
    let (r, encoding, _) = reader(&mut file, args["encoding"].as_str()?).ok()?;
    let mut text = String::new();
    let mut count = 0;
    let mut cr = false;
    let status = decode(r.take(8 * limit as u64 + 8), encoding, false, |s| {
        for c in s.chars() {
            if count >= limit {
                return Err("preview full".into());
            }
            let prev = cr;
            cr = c == '\r';
            if prev && c == '\n' {
                continue;
            }
            text.push(if cr { '\n' } else { c });
            count += 1;
        }
        Ok(())
    });
    if count < limit && status.is_err() {
        return None;
    }
    Some(json!(crate::compact(&text, limit)))
}
fn text(mut file: File, enc: &str, summary: bool, out: &mut Output) -> Result<()> {
    let size = file.metadata()?.len();
    let budget = (out.remaining * 4).max(65536) as u64;
    let (r, encoding, bom) = reader(&mut file, enc)?;
    if summary {
        out.issue("large_log_summary:head_errors_context_tail")?;
    }
    let mut lines = Lines {
        out,
        summary,
        tail: VecDeque::new(),
        following: 0,
        last: 0,
        no: 1,
    };
    let mut line = String::new();
    let mut cr = false;
    let mut count = 0;
    decode(r.take(budget - bom as u64), encoding, size > budget, |s| {
        for mut c in s.chars() {
            let prev = cr;
            cr = c == '\r';
            if prev && c == '\n' {
                continue;
            }
            if cr {
                c = '\n'
            }
            line.push(c);
            count += 1;
            if c == '\n' || count == 65536 {
                lines.line(std::mem::take(&mut line))?;
                count = 0;
            }
        }
        Ok(())
    })?;
    if !line.is_empty() {
        lines.line(line)?
    }
    if size > budget {
        lines.out.issue("document_input_limit")?
    }
    for (i, s) in lines.tail {
        if i > lines.last {
            lines
                .out
                .block(format!("日志行 {i}（已读范围尾部摘要）"), s)?
        }
    }
    Ok(())
}
fn pdf(file: File, out: &mut Output) -> Result<()> {
    let mut r = BufReader::new(file);
    let mut page = 0;
    loop {
        let mut b = Vec::new();
        let cap = (out.remaining * 4 + 65536).min(12 * 1024 * 1024);
        let n = r.by_ref().take(cap as u64).read_until(12, &mut b)?;
        if n == 0 {
            break;
        }
        let term = b.last() == Some(&12);
        if term {
            b.pop();
        } else if n == cap {
            return Err("pdf page too large".into());
        }
        let text = String::from_utf8(b)?
            .replace("\r\n", "\n")
            .replace('\r', "\n");
        if !term && text.trim_matches(space).is_empty() {
            break;
        }
        page += 1;
        out.record(json!(["page", page, text]))?;
    }
    Ok(())
}
fn run(args: &Value, out: &mut Output) -> Result<()> {
    let file = regular(args["path"].as_str().ok_or("path")?)?;
    match args["kind"].as_str().ok_or("kind")? {
        "text" => text(
            file,
            args["encoding"].as_str().ok_or("encoding")?,
            args["summary"] == true,
            out,
        ),
        "pdf-layer" => pdf(file, out),
        "ppt-binary" | "doc" => crate::legacy::read(file, args, out),
        "rtf" => rtf(file, out),
        kind => crate::office::read(file, kind, out),
    }
}
// Tiny plain files can share the resident worker without starting a process per file.
pub fn small(args: &Value) -> Option<Value> {
    let limit = args["limit"].as_u64()?.clamp(1024, 67108864) as usize;
    let file = regular(args["path"].as_str()?).ok()?;
    if file.metadata().ok()?.len() > 65536 {
        return None;
    }
    let mut out = Output {
        writer: Box::new(io::sink()),
        remaining: limit,
        rows: Some(Vec::new()),
        batch: String::new(),
        pairs: 0,
        group: true,
    };
    let result = text(
        file,
        args["encoding"].as_str()?,
        args["summary"] == true,
        &mut out,
    );
    let done = match result {
        Ok(()) => json!(["done"]),
        Err(e) if e.to_string() == "document_text_limit" => {
            json!(["done", format!("document_text_limit:{limit}")])
        }
        _ => return None,
    };
    out.flush_blocks().ok()?;
    let mut rows = out.rows?;
    rows.push(done);
    Some(Value::Array(rows))
}
pub fn stream() -> io::Result<()> {
    let args: Value = serde_json::from_reader(io::stdin().take(131072))?;
    let limit = args["limit"]
        .as_u64()
        .unwrap_or(8388608)
        .clamp(1024, 67108864) as usize;
    let mut out = Output {
        writer: Box::new(io::BufWriter::new(io::stdout())),
        remaining: limit,
        rows: None,
        batch: String::new(),
        pairs: 0,
        group: matches!(
            args["kind"].as_str(),
            Some("text" | "docx" | "xlsx" | "odf")
        ),
    };
    let result = match run(&args, &mut out) {
        Ok(()) => json!(["done"]),
        Err(e) if e.to_string() == "document_text_limit" => {
            json!(["done", format!("document_text_limit:{limit}")])
        }
        Err(e) => json!(["error", e.to_string()]),
    };
    out.flush_blocks()
        .map_err(|e| io::Error::other(e.to_string()))?;
    writeln!(out.writer, "{}", result)?;
    out.writer.flush()
}
fn rtf(file: File, out: &mut Output) -> Result<()> {
    let limit = (out.remaining * 4).max(65536);
    let mut data = Vec::new();
    file.take(limit as u64 + 1).read_to_end(&mut data)?;
    out.issue("rtf:visible_text_only")?;
    if data.len() > limit {
        data.truncate(limit);
        out.issue("document_input_limit")?;
    }
    let pattern = regex::bytes::Regex::new(
        r"(?s-u)\\([a-zA-Z]+)(-?\d+)? ?|\\'([0-9a-fA-F]{2})|\\([^a-zA-Z])|([{}])|([^\\{}]+)",
    )?;
    let mut stack = vec![];
    let (mut skip, mut uc, mut cp) = (false, 1, 1252);
    let mut discard = 0;
    let mut units = Vec::<u16>::new();
    let mut pending = Vec::<u8>::new();
    let flush = |units: &mut Vec<u16>, bytes: &mut Vec<u8>, cp: i32| -> Result<()> {
        if !bytes.is_empty() {
            if bytes.is_ascii() && matches!(cp, 1252 | 936 | 950 | 932) {
                units.extend(bytes.drain(..).map(u16::from));
                return Ok(());
            }
            let name = if cp == 65001 {
                String::from("UTF-8")
            } else {
                format!("CP{cp}")
            };
            decode(&bytes[..], &name, false, |s| {
                units.extend(s.encode_utf16());
                Ok(())
            })?;
            bytes.clear()
        }
        Ok(())
    };
    let mut at = 0;
    while at < data.len() {
        let Some(cap) = pattern.captures_at(&data, at) else {
            break;
        };
        at = cap.get(0).unwrap().end();
        if let Some(b) = cap.get(5) {
            flush(&mut units, &mut pending, cp)?;
            if b.as_bytes() == b"{" {
                if stack.len() >= 256 {
                    return Err("rtf_nesting_limit".into());
                }
                stack.push((skip, uc, cp))
            } else if let Some(v) = stack.pop() {
                (skip, uc, cp) = v
            }
        } else if let Some(w) = cap.get(1) {
            let number = cap
                .get(2)
                .and_then(|x| std::str::from_utf8(x.as_bytes()).ok()?.parse::<i32>().ok());
            let word = std::str::from_utf8(w.as_bytes())?;
            match word {
                "bin" => at = at.saturating_add(number.unwrap_or(0).max(0) as usize),
                "uc" => uc = number.unwrap_or(1).clamp(0, 16),
                "ansicpg" => {
                    flush(&mut units, &mut pending, cp)?;
                    cp = number.unwrap_or(1252)
                }
                "fonttbl" | "colortbl" | "stylesheet" | "info" | "pict" | "object" | "filetbl"
                | "listtable" | "listoverridetable" | "xmlnstbl" | "datastore" | "themedata"
                | "generator" | "fldinst" => {
                    flush(&mut units, &mut pending, cp)?;
                    skip = true
                }
                _ if !skip => {
                    let code = match word {
                        "u" => {
                            discard = uc;
                            number.unwrap_or(0) as u16
                        }
                        "par" | "line" => 10,
                        "tab" => 9,
                        "emdash" => 0x2014,
                        "endash" => 0x2013,
                        "bullet" => 0x2022,
                        "lquote" => 0x2018,
                        "rquote" => 0x2019,
                        "ldblquote" => 0x201c,
                        "rdblquote" => 0x201d,
                        _ => continue,
                    };
                    flush(&mut units, &mut pending, cp)?;
                    units.push(code)
                }
                _ => {}
            }
        } else if cap.get(4).map(|m| m.as_bytes()) == Some(b"*") {
            flush(&mut units, &mut pending, cp)?;
            skip = true
        } else if !skip {
            let val = if let Some(h) = cap.get(3) {
                vec![u8::from_str_radix(std::str::from_utf8(h.as_bytes())?, 16)?]
            } else if let Some(e) = cap.get(4) {
                match e.as_bytes() {
                    b"~" => vec![32],
                    b => b.to_vec(),
                }
            } else {
                cap[6]
                    .iter()
                    .copied()
                    .filter(|c| !matches!(c, 10 | 13))
                    .collect()
            };
            let n = val.len().min(discard as usize);
            discard -= n as i32;
            pending.extend_from_slice(&val[n..]);
        }
    }
    flush(&mut units, &mut pending, cp)?;
    let mut chunk = String::new();
    for (i, c) in char::decode_utf16(units).enumerate() {
        if i > 0 && i % 65536 == 0 {
            out.block("RTF 正文", &chunk)?;
            chunk.clear()
        }
        chunk.push(c.unwrap_or('\u{fffd}'))
    }
    out.block("RTF 正文", chunk)
}
