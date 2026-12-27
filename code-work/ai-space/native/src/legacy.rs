//! The bundled OLE codec supplies only the named compound-file streams. Parse
//! main-story pieces and live PowerPoint records, never scan raw binary text.
use crate::extract::{regular, Output, Result};
use serde_json::Value;
use std::{
    collections::{HashMap, HashSet},
    fs::File,
    io::Read,
    time::Instant,
};
fn u16at(b: &[u8], p: usize) -> Result<usize> {
    Ok(u16::from_le_bytes(b.get(p..p + 2).ok_or("short uint16")?.try_into()?) as usize)
}
fn u32at(b: &[u8], p: usize) -> Result<usize> {
    Ok(u32::from_le_bytes(b.get(p..p + 4).ok_or("short uint32")?.try_into()?) as usize)
}
fn wide(b: &[u8]) -> Result<String> {
    if b.len() % 2 != 0 {
        return Err("odd unicode string".into());
    }
    Ok(
        char::decode_utf16(b.chunks_exact(2).map(|v| u16::from_le_bytes([v[0], v[1]])))
            .collect::<std::result::Result<String, _>>()?,
    )
}
fn bytes(f: File, cap: usize) -> Result<Vec<u8>> {
    let mut data = vec![];
    f.take(cap as u64 + 1).read_to_end(&mut data)?;
    if data.len() > cap {
        return Err("legacy stream budget".into());
    }
    Ok(data)
}
fn doc(data: &[u8], table: &[u8], out: &mut Output) -> Result<()> {
    if data.len() < 154 || u16at(data, 10)? & 0x0100 != 0 {
        return Err("encrypted or truncated Word".into());
    }
    let lw = 34 + 2 * u16at(data, 32)?;
    let main = u32at(data, lw + 14)?;
    let pairs = lw + 2 + 4 * u16at(data, lw)?;
    if u16at(data, pairs)? <= 33 {
        return Err("Word version".into());
    }
    let offset = pairs + 2 + 33 * 8;
    let fc = u32at(data, offset)?;
    let clx = table
        .get(fc..fc.checked_add(u32at(data, offset + 4)?).ok_or("overflow")?)
        .ok_or("bad CLX")?;
    let mut at = 0;
    while clx.get(at) == Some(&1) {
        at += 3 + u16at(clx, at + 1)?
    }
    if clx.get(at) != Some(&2) {
        return Err("missing CLX".into());
    }
    let size = u32at(clx, at + 1)?;
    let plc_at = at.checked_add(5).ok_or("overflow")?;
    let plc = clx
        .get(plc_at..plc_at.checked_add(size).ok_or("overflow")?)
        .ok_or("short PLC")?;
    if size < 16 || (size - 4) % 12 != 0 {
        return Err("PLC size".into());
    }
    let pieces = (size - 4) / 12;
    let mut line = String::new();
    let mut n = 0;
    let mut len = 0;
    let fields = regex::Regex::new("\x13[^\x14\x15]*\x14?")?;
    let mut emit = |s: &str, controls: bool| -> Result<()> {
        let mut text = fields.replace_all(s, "").replace('\x15', "");
        if controls {
            text = text.replace(
                |c| matches!(c,'\0'..='\x08'|'\x0b'|'\x0c'|'\x0e'..='\x1f'),
                " ",
            )
        }
        if !text.trim().is_empty() {
            n += 1;
            out.block(format!("旧版Word 正文段落 {n}"), text)?
        }
        Ok(())
    };
    for i in 0..pieces {
        let start = u32at(plc, i * 4)?;
        let end = u32at(plc, i * 4 + 4)?.min(main);
        if end <= start {
            break;
        }
        let raw = u32at(plc, 4 * (pieces + 1) + i * 8 + 2)?;
        let compressed = raw & 0x40000000 != 0;
        let pos = (raw & 0x3fffffff) / if compressed { 2 } else { 1 };
        let width = if compressed { 1 } else { 2 };
        let span = (end - start).checked_mul(width).ok_or("overflow")?;
        let part = data
            .get(pos..pos.checked_add(span).ok_or("overflow")?)
            .ok_or("truncated text")?;
        let text = if compressed {
            let mut result = String::new();
            crate::extract::decode(part, "CP1252", false, |s| {
                result.push_str(s);
                Ok(())
            })?;
            result
        } else {
            wide(part)?
        };
        for c in text.chars() {
            if c == '\r' || len == 8192 {
                emit(&line, true)?;
                line.clear();
                len = 0;
            }
            if c != '\r' {
                line.push(c);
                len += 1;
            }
        }
    }
    emit(&line, false)
}
struct Slides<'a> {
    data: &'a [u8],
    dir: HashMap<usize, usize>,
    left: usize,
    start: Instant,
}
#[derive(Clone, Copy)]
struct Record {
    flags: usize,
    kind: usize,
    begin: usize,
    end: usize,
}
impl Slides<'_> {
    fn record(&mut self, i: usize, limit: usize) -> Result<Record> {
        if self.left == 0 || self.start.elapsed().as_secs() >= 30 {
            return Err("record budget".into());
        }
        self.left -= 1;
        let begin = i.checked_add(8).ok_or("invalid record")?;
        let end = begin
            .checked_add(u32at(self.data, i + 4)?)
            .ok_or("invalid record")?;
        if end > limit {
            return Err("invalid record".into());
        }
        Ok(Record {
            flags: u16at(self.data, i)?,
            kind: u16at(self.data, i + 2)?,
            begin,
            end,
        })
    }
    fn object(&mut self, id: usize, kind: usize) -> Result<Record> {
        let r = self.record(*self.dir.get(&id).ok_or("missing object")?, self.data.len())?;
        if r.kind != kind || r.flags & 15 != 15 {
            return Err("object type".into());
        }
        Ok(r)
    }
    fn current(&mut self, user: &[u8]) -> Result<Record> {
        if user.len() < 28 || u16at(user, 2)? != 0xff6 || u32at(user, 12)? != 0xe391c05f {
            return Err("invalid current user".into());
        }
        let mut i = u32at(user, 16)?;
        let mut id = None;
        let b = self.data;
        for _ in 0..4096 {
            let edit = self.record(i, b.len())?;
            let p = edit.begin;
            if edit.kind != 0xff5
                || !matches!(edit.end - p, 28 | 32)
                || (edit.end - p == 32 && u32at(b, p + 28)? != 0)
            {
                return Err("unsupported edit".into());
            }
            let prev = u32at(b, p + 8)?;
            let dir = self.record(u32at(b, p + 12)?, b.len())?;
            if dir.kind != 0x1772 {
                return Err("directory type".into());
            }
            id.get_or_insert(u32at(b, p + 16)?);
            let mut k = dir.begin;
            while k < dir.end {
                let h = u32at(b, k)?;
                k += 4;
                let first = h & 0xfffff;
                let count = h >> 20;
                if first == 0 || count == 0 || first + count > 0x100000 || k + 4 * count > dir.end {
                    return Err("directory bounds".into());
                }
                for index in first..first + count {
                    let target = u32at(b, k)?;
                    k += 4;
                    if target + 8 > b.len() || self.dir.len() > 200000 {
                        return Err("directory limit".into());
                    }
                    self.dir.entry(index).or_insert(target);
                }
            }
            if prev == 0 {
                return self.object(id.unwrap(), 0x3e8);
            }
            if prev >= i {
                return Err("edit order".into());
            }
            i = prev;
        }
        Err("too many edits".into())
    }
    fn text(&self, r: Record) -> Result<String> {
        let b = &self.data[r.begin..r.end];
        let text = if r.kind == 0xfa0 {
            wide(b)?
        } else {
            b.iter().map(|&c| c as char).collect()
        };
        Ok(text
            .replace("\r\n", "\n")
            .replace(['\r', '\x0b'], "\n")
            .replace(|c: char| c.is_control() && c != '\n' && c != '\t', "")
            .trim()
            .to_owned())
    }
    fn shape(
        &mut self,
        parent: Record,
        depth: usize,
        outline: &[Vec<String>],
        used: &mut HashSet<usize>,
        parts: &mut Vec<String>,
        budget: &mut usize,
    ) -> Result<()> {
        if depth > 64 {
            return Err("shape depth".into());
        }
        let mut i = parent.begin;
        while i < parent.end {
            let r = self.record(i, parent.end)?;
            i = r.end;
            match r.kind {
                0xf9e if parent.kind == 0xf00d => {
                    if r.end - r.begin != 4 {
                        return Err("bad outline index".into());
                    }
                    let index = u32at(self.data, r.begin)?;
                    used.insert(index);
                    let items = outline.get(index).ok_or("outline index")?;
                    for part in items {
                        *budget = budget.checked_sub(part.len() + 1).ok_or("outline budget")?;
                        parts.push(part.clone());
                    }
                }
                0xfa0 | 0xfa8 if parent.kind == 0xf00d => {
                    let text = self.text(r)?;
                    if !text.is_empty() {
                        *budget = budget.checked_sub(text.len() + 1).ok_or("outline budget")?;
                        parts.push(text)
                    }
                }
                0x40c | 0xf002 | 0xf003 | 0xf004 | 0xf00d => {
                    self.shape(r, depth + 1, outline, used, parts, budget)?
                }
                _ => {}
            }
        }
        Ok(())
    }
    fn emit(
        &mut self,
        num: usize,
        id: usize,
        outline: &[Vec<String>],
        out: &mut Output,
    ) -> Result<bool> {
        let r = self.object(id, 0x3ee)?;
        let mut used = HashSet::new();
        let mut parts = vec![];
        let mut budget = 16 * 1024 * 1024;
        self.shape(r, 0, outline, &mut used, &mut parts, &mut budget)?;
        for (i, values) in outline.iter().enumerate() {
            if !used.contains(&i) {
                parts.extend(values.iter().cloned())
            }
        }
        if parts.is_empty() {
            out.issue(format!("legacy_ppt_page_without_text:{num}"))?;
            Ok(false)
        } else {
            out.block(format!("第 {num} 页（旧版演示）"), parts.join("\n"))?;
            Ok(true)
        }
    }
    fn parse(&mut self, user: &[u8], out: &mut Output) -> Result<()> {
        let doc = self.current(user)?;
        let mut i = doc.begin;
        let mut found = false;
        let mut present = false;
        while i < doc.end {
            let list = self.record(i, doc.end)?;
            i = list.end;
            if list.kind != 0xff0 || list.flags >> 4 != 0 {
                continue;
            }
            if present {
                return Err("duplicate slides".into());
            }
            present = true;
            let mut at = list.begin;
            let mut current = None;
            let mut num = 0;
            let mut seen_slides = HashSet::new();
            let mut outline: Vec<Vec<String>> = vec![];
            while at < list.end {
                let r = self.record(at, list.end)?;
                at = r.end;
                match r.kind {
                    0x3f3 => {
                        if r.end - r.begin < 20 {
                            return Err("slide reference".into());
                        }
                        if let Some(id) = current {
                            if seen_slides.insert(id) {
                                found |= self.emit(num, id, &outline, out)?
                            }
                        }
                        current = Some(u32at(self.data, r.begin)?);
                        num += 1;
                        outline.clear()
                    }
                    0xf9f if current.is_some() => outline.push(vec![]),
                    0xfa0 | 0xfa8 if current.is_some() => {
                        let s = self.text(r)?;
                        let group = outline.last_mut().ok_or("outline missing")?;
                        if !s.is_empty() {
                            group.push(s)
                        }
                    }
                    _ => {}
                }
            }
            if let Some(id) = current {
                if seen_slides.insert(id) {
                    found |= self.emit(num, id, &outline, out)?
                }
            }
        }
        if !found {
            return Err("no visible text".into());
        }
        Ok(())
    }
}
pub fn read(file: File, args: &Value, out: &mut Output) -> Result<()> {
    let b = bytes(file, 128 << 20)?;
    let other = regular(args["other"].as_str().ok_or("second stream")?)?;
    if args["kind"] == "doc" {
        out.issue("legacy_word:main_text_only;layout_not_preserved")?;
        doc(&b, &bytes(other, 128 << 20)?, out)
    } else {
        out.issue("legacy_ppt:slide_text_only")?;
        Slides {
            data: &b,
            dir: HashMap::new(),
            left: 1000000,
            start: Instant::now(),
        }
        .parse(&bytes(other, 4096)?, out)
    }
}
