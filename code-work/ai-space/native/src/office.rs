//! Pull Office XML directly from archive members. Never unpack paths or follow
//! external targets. Discard each completed paragraph, shared string or row.
use crate::extract::{Output, Result};
use quick_xml::{events::Event, name::ResolveResult, NsReader, XmlVersion};
use regex::Regex;
use std::{
    collections::{HashMap, HashSet},
    fs::File,
    io::{BufReader, Read},
};
use zip::ZipArchive;
type Archive = ZipArchive<File>;
type Names = HashSet<String>;
const XML_LIMIT: u64 = 128 * 1024 * 1024;
const ARCHIVE_XML_BUDGET: u64 = 256 * 1024 * 1024;
const MAX_ARCHIVE_ENTRIES: usize = 16384;
const MAX_HEADING_DEPTH: usize = 16;
const VERSION: XmlVersion = XmlVersion::Implicit1_0;
std::thread_local! {
    static REMAINING_XML_BUDGET: std::cell::Cell<u64> = const { std::cell::Cell::new(ARCHIVE_XML_BUDGET) };
}
#[derive(Default)]
struct Node {
    tag: String,
    attrs: HashMap<String, String>,
    text: String,
    tail: String,
    children: Vec<Node>,
}
impl Node {
    fn a(&self, key: &str) -> &str {
        self.attrs.get(key).map(String::as_str).unwrap_or("")
    }
    fn kids<'a>(&'a self, name: &'a str) -> impl Iterator<Item = &'a Node> {
        self.children.iter().filter(move |c| c.tag == name)
    }
    fn walk(&self) -> impl Iterator<Item = &Node> {
        let mut stack = vec![self];
        std::iter::from_fn(move || {
            let n = stack.pop()?;
            stack.extend(n.children.iter().rev());
            Some(n)
        })
    }
    fn leaf(&self, name: &str) -> &str {
        self.children
            .iter()
            .find(|c| c.tag == name)
            .map(|c| c.text.as_str())
            .unwrap_or("")
    }
    fn append(&mut self, s: &str) {
        if let Some(child) = self.children.last_mut() {
            child.tail.push_str(s)
        } else {
            self.text.push_str(s)
        }
    }
    fn all(&self, s: &mut String) {
        s.push_str(&self.text);
        for c in &self.children {
            c.all(s);
            s.push_str(&c.tail)
        }
    }
    fn runs(&self) -> String {
        self.walk()
            .filter(|n| n.tag == "t")
            .map(|n| n.text.as_str())
            .collect()
    }
}
fn parse(
    a: &mut Archive,
    path: &str,
    scope: &str,
    mut emit: impl FnMut(Node) -> Result<()>,
) -> Result<()> {
    let f = a.by_name(path)?;
    if f.size() > XML_LIMIT {
        return Err("xml_input_limit:128_MiB".into());
    }
    let remaining_budget = REMAINING_XML_BUDGET.with(|b| b.get());
    if f.size() > remaining_budget {
        return Err("archive_xml_budget_exceeded".into());
    }
    REMAINING_XML_BUDGET.with(|b| b.set(remaining_budget.saturating_sub(f.size())));
    let mut reader = NsReader::from_reader(BufReader::new(f.take(XML_LIMIT.min(remaining_budget) + 1)));
    reader.config_mut().expand_empty_elements = true;
    let mut buf = vec![];
    let mut stack = Vec::<Node>::new();
    let mut record = None;
    let mut roots = 0;
    let mut nodes = 0;
    loop {
        buf.clear();
        let ev = reader.read_event_into(&mut buf)?;
        if reader.buffer_position() > XML_LIMIT {
            return Err("xml_input_limit:128_MiB".into());
        }
        match ev {
            Event::Start(e) => {
                if stack.is_empty() {
                    roots += 1;
                }
                if roots > 1 || stack.len() >= 256 {
                    return Err("xml_structure_limit".into());
                }
                if matches!(
                    reader.resolver().resolve_element(e.name()).0,
                    ResolveResult::Unknown(_)
                ) {
                    return Err("unbound prefix".into());
                }
                let mut node = Node {
                    tag: std::str::from_utf8(e.local_name().as_ref())?.into(),
                    ..Default::default()
                };
                for attr in e.attributes() {
                    let attr = attr?;
                    if attr.key.as_ref().starts_with(b"xmlns") {
                        continue;
                    }
                    let (ns, k) = reader.resolver().resolve_attribute(attr.key);
                    let mut key = std::str::from_utf8(k.as_ref())?;
                    const REL: &[u8] =
                        b"http://schemas.openxmlformats.org/officeDocument/2006/relationships";
                    match ns {
                        ResolveResult::Bound(v) if key == "id" && v.as_ref() == REL => key = "r:id",
                        ResolveResult::Unknown(_) => return Err("unbound attribute prefix".into()),
                        _ => {}
                    }
                    node.attrs
                        .entry(key.into())
                        .or_insert(attr.normalized_value(VERSION)?.into_owned());
                }
                let parent = stack.last().map(|v| v.tag.as_str()).unwrap_or("");
                if record.is_none()
                    && match scope {
                        "root" => stack.is_empty(),
                        "body" => parent == "body",
                        "row" => node.tag == "row" && parent == "sheetData" && stack.len() == 2,
                        "si" => node.tag == "si",
                        "odf" => matches!(node.tag.as_str(), "p" | "h"),
                        _ => false,
                    }
                {
                    record = Some(stack.len());
                    nodes = 0;
                }
                if record.is_some() {
                    nodes += 1;
                    if nodes > 400000 {
                        return Err("xml_record_limit".into());
                    }
                }
                stack.push(node);
            }
            Event::End(_) => {
                let node = stack.pop().ok_or("unbalanced XML")?;
                if record == Some(stack.len()) {
                    emit(node)?;
                    record = None;
                } else if record.is_some() {
                    stack.last_mut().ok_or("missing root")?.children.push(node);
                }
            }
            Event::DocType(_) => return Err("xml_dtd_not_supported".into()),
            Event::Text(t) => {
                let s = t.xml_content(VERSION)?;
                if stack.is_empty() && !s.trim().is_empty() {
                    return Err("trailing XML content".into());
                }
                if record.is_some() {
                    stack.last_mut().unwrap().append(&s)
                }
            }
            Event::CData(t) => {
                if record.is_some() {
                    stack.last_mut().unwrap().append(&t.xml_content(VERSION)?)
                }
            }
            Event::GeneralRef(r) => {
                let s = quick_xml::escape::unescape(&format!("&{};", r.decode()?))?.into_owned();
                if record.is_some() {
                    stack.last_mut().unwrap().append(&s)
                }
            }
            Event::Eof => break,
            _ => {}
        }
    }
    if roots != 1 || !stack.is_empty() {
        return Err("incomplete XML".into());
    }
    Ok(())
}
fn root(a: &mut Archive, path: &str) -> Result<Node> {
    let mut result = None;
    parse(a, path, "root", |n| {
        result = Some(n);
        Ok(())
    })?;
    result.ok_or_else(|| "empty XML".into())
}
fn short(s: &str) -> String {
    s.chars().take(160).collect()
}
fn rels(a: &mut Archive, dir: &str, file: &str) -> Result<HashMap<String, String>> {
    let mut map = HashMap::new();
    for e in root(a, &format!("{dir}/_rels/{file}.rels"))?.children {
        if e.a("TargetMode") == "External" {
            continue;
        }
        let target = e.a("Target");
        let mut parts = if target.starts_with('/') {
            vec![]
        } else {
            vec![dir]
        };
        for p in target.split('/') {
            match p {
                "" | "." => {}
                ".." => {
                    parts.pop().ok_or("invalid relationship")?;
                }
                _ => parts.push(p),
            }
        }
        map.insert(e.a("Id").to_owned(), parts.join("/"));
    }
    Ok(map)
}
fn numbered(names: &Names, prefix: &str) -> Vec<String> {
    let mut v: Vec<_> = names
        .iter()
        .filter_map(|s| {
            Some((
                s.strip_prefix(prefix)?
                    .strip_suffix(".xml")?
                    .parse::<u32>()
                    .ok()?,
                s.clone(),
            ))
        })
        .collect();
    v.sort();
    v.into_iter().map(|p| p.1).collect()
}
fn word(n: &Node) -> String {
    fn visit(n: &Node, s: &mut String) {
        match n.tag.as_str() {
            "instrText" | "del" | "delText" => {}
            "r" if n.walk().any(|c| {
                c.tag == "vanish"
                    && !matches!(
                        c.a("val").to_ascii_lowercase().as_str(),
                        "0" | "false" | "off"
                    )
            }) => {}
            "t" => s.push_str(&n.text),
            "tab" => s.push('\t'),
            "br" | "cr" => s.push('\n'),
            _ => {
                for child in &n.children {
                    visit(child, s)
                }
            }
        }
    }
    let mut s = String::new();
    visit(n, &mut s);
    s.trim().to_owned()
}
fn table(n: &Node) -> Result<Vec<(usize, String)>> {
    let mut headers = HashMap::new();
    let mut result = vec![];
    for (i, row) in n.kids("tr").enumerate() {
        let mut col = 1 + row
            .walk()
            .find(|c| c.tag == "gridBefore")
            .and_then(|c| c.a("val").parse::<u32>().ok())
            .unwrap_or(0)
            .min(65536);
        let mut values = vec![];
        for cell in row.kids("tc") {
            let mut text = cell
                .kids("p")
                .map(word)
                .filter(|s| !s.is_empty())
                .collect::<Vec<_>>()
                .join(" / ");
            for nested in cell.kids("tbl") {
                for (num, s) in table(nested)? {
                    text += &format!(" / 嵌套表格行{num} {s}")
                }
            }
            let span = cell
                .walk()
                .find(|e| e.tag == "gridSpan")
                .and_then(|v| v.a("val").parse::<u32>().ok())
                .unwrap_or(1);
            if !(1..=16384).contains(&span) || col > 65536 {
                return Err("table span limit".into());
            }
            let mut label = format!("列{col}");
            if span > 1 {
                label += &format!("-{}", col + span - 1)
            }
            if i == 0 {
                let head = short(&text);
                if !head.is_empty() {
                    for k in col..col + span {
                        headers.insert(k, head.clone());
                    }
                }
            } else if let Some(head) = headers.get(&col) {
                label += &format!(" ({head})")
            }
            if let Some(m) = cell.walk().find(|e| e.tag == "vMerge") {
                let v = m.attrs.get("val").map(String::as_str).unwrap_or("continue");
                if !v.is_empty() {
                    label += &format!("（纵向合并:{v}）")
                }
            }
            values.push(format!("{label}: {text}"));
            col += span;
        }
        if !values.is_empty() {
            result.push((i + 1, values.join(" | ")))
        }
    }
    Ok(result)
}
struct Word {
    styles: HashMap<String, usize>,
    heading: Regex,
    heads: Vec<String>,
    paragraph: usize,
    tables: usize,
}
impl Word {
    fn prefix(&self) -> String {
        if self.heads.is_empty() {
            String::new()
        } else {
            format!("章节: {} | ", self.heads.join(" > "))
        }
    }
    fn emit(&mut self, n: &Node, out: &mut Output) -> Result<()> {
        match n.tag.as_str() {
            "p" => {
                self.paragraph += 1;
                let text = word(n);
                if text.is_empty() {
                    return Ok(());
                }
                let mut level = 0;
                for c in n.walk() {
                    if c.tag == "outlineLvl" {
                        level = c.a("val").parse::<usize>().unwrap_or(0).min(255) + 1
                    } else if c.tag == "pStyle" && level == 0 {
                        let sid = c.a("val");
                        level = self
                            .styles
                            .get(sid)
                            .copied()
                            .or_else(|| self.heading.captures(sid)?[1].parse().ok())
                            .unwrap_or(0)
                    }
                }
                if level > 0 {
                    let depth = level.min(MAX_HEADING_DEPTH);
                    self.heads.truncate(depth - 1);
                    self.heads.push(short(&text));
                }
                out.block(format!("{}段落 {}", self.prefix(), self.paragraph), text)?;
            }
            "tbl" => {
                self.tables += 1;
                for (i, text) in table(n)? {
                    out.block(format!("{}表格 {} 行{i}", self.prefix(), self.tables), text)?
                }
            }
            "sdt" | "sdtContent" | "customXml" => {
                for child in &n.children {
                    if !matches!(child.tag.as_str(), "sdtPr" | "sdtEndPr" | "customXmlPr") {
                        self.emit(child, out)?
                    }
                }
            }
            "sectPr" => {}
            tag => {
                let text = word(n);
                if !text.is_empty() {
                    out.issue(format!("nonstandard_body_element:{tag}"))?;
                    out.block("正文扩展", text)?
                }
            }
        }
        Ok(())
    }
}
fn docx(a: &mut Archive, names: &Names, out: &mut Output) -> Result<()> {
    let mut doc = Word {
        styles: HashMap::new(),
        heading: Regex::new(r"(?i)(?:heading|标题)\s*(\d)")?,
        heads: vec![],
        paragraph: 0,
        tables: 0,
    };
    if names.contains("word/styles.xml") {
        for style in root(a, "word/styles.xml")?.children {
            for n in style.walk().filter(|v| v.tag == "outlineLvl") {
                doc.styles.insert(
                    style.a("styleId").to_owned(),
                    n.a("val").parse::<usize>().unwrap_or(0).min(255) + 1,
                );
            }
        }
    }
    parse(a, "word/document.xml", "body", |n| doc.emit(&n, out))
}
fn drawing(n: &Node) -> String {
    let p: Vec<_> = n.walk().filter(|v| v.tag == "p").map(Node::runs).collect();
    if p.is_empty() {
        n.walk()
            .filter(|v| v.tag == "t")
            .map(|v| v.text.as_str())
            .collect::<Vec<_>>()
            .join(" ")
    } else {
        p.join("\n")
    }
    .trim()
    .to_owned()
}
fn slides(a: &mut Archive, names: &Names, out: &mut Output) -> Result<()> {
    let mut order = vec![];
    if names.contains("ppt/presentation.xml") && names.contains("ppt/_rels/presentation.xml.rels") {
        let map = rels(a, "ppt", "presentation.xml")?;
        let doc = root(a, "ppt/presentation.xml")?;
        for e in doc.kids("sldIdLst").flat_map(|g| g.kids("sldId")) {
            let id = e.a("r:id");
            if let Some(path) = map.get(id) {
                order.push(path.clone())
            } else {
                out.issue(format!("missing_slide_relationship:{id}"))?
            }
        }
    } else {
        out.issue("slide_relationships_missing:natural_order_fallback")?;
        order = numbered(names, "ppt/slides/slide");
    }
    for (i, path) in order.iter().enumerate() {
        if !names.contains(path) {
            out.issue(format!("missing_slide:{path}"))?;
            continue;
        }
        let doc = root(a, path)?;
        let mut loc = format!("第 {} 页", i + 1);
        if let Some(title) = doc.walk().find(|n| {
            n.tag == "sp"
                && n.walk()
                    .any(|p| p.tag == "ph" && matches!(p.a("type"), "title" | "ctrTitle"))
        }) {
            let v = drawing(title);
            if !v.is_empty() {
                loc += &format!(" | {}", short(&v))
            }
        }
        let Some(tree) = doc.walk().find(|n| n.tag == "spTree") else {
            out.block(&loc, drawing(&doc))?;
            continue;
        };
        for shape in &tree.children {
            if shape
                .walk()
                .any(|n| n.tag == "ph" && matches!(n.a("type"), "sldNum" | "dt" | "ftr" | "hdr"))
            {
                continue;
            }
            let mut tables = shape.walk().filter(|n| n.tag == "tbl").peekable();
            if tables.peek().is_none() {
                out.block(&loc, drawing(shape))?;
                continue;
            }
            for (t, tab) in tables.enumerate() {
                for (r, row) in tab.kids("tr").enumerate() {
                    let s = row
                        .kids("tc")
                        .enumerate()
                        .map(|(c, v)| format!("列{}: {}", c + 1, drawing(v)))
                        .collect::<Vec<_>>()
                        .join(" | ");
                    out.block(format!("{loc} 表格{} 行{}", t + 1, r + 1), s)?;
                }
            }
        }
    }
    Ok(())
}
fn date_styles(a: &mut Archive, names: &Names) -> Result<HashSet<usize>> {
    let mut dates = HashSet::new();
    if !names.contains("xl/styles.xml") {
        return Ok(dates);
    }
    let root = root(a, "xl/styles.xml")?;
    let strip = Regex::new(r#""[^"]*"|\\.|\[[^\]]*\]"#)?;
    let custom: HashMap<_, _> = root
        .walk()
        .filter(|v| v.tag == "numFmt")
        .map(|v| {
            (
                v.a("numFmtId"),
                strip
                    .replace_all(v.a("formatCode"), "")
                    .to_ascii_lowercase(),
            )
        })
        .collect();
    for group in root.kids("cellXfs") {
        for (i, n) in group.children.iter().enumerate() {
            let id = n.a("numFmtId");
            if matches!(id.parse::<u32>().unwrap_or(0),14..=22|27..=36|45..=47|50..=58)
                || custom
                    .get(id)
                    .is_some_and(|p| p.contains(['y', 'd', 'h', 's']))
            {
                dates.insert(i);
            }
        }
    }
    Ok(dates)
}
fn date(value: &str, epoch: bool) -> std::result::Result<String, String> {
    let mut days = value
        .parse::<f64>()
        .map_err(|_| format!("could not convert string to float: '{value}'"))?;
    if !epoch && days > 0. && days < 60. {
        days += 1.
    }
    if !days.is_finite() || days.abs() > 999999999. {
        return Err("Python int too large to convert to C int".into());
    }
    let base = if epoch {
        time::Date::from_ordinal_date(1904, 1)
    } else {
        time::Date::from_ordinal_date(1899, 364)
    }
    .unwrap()
    .midnight();
    let d = base
        .checked_add(time::Duration::days(days.trunc() as i64))
        .and_then(|d| {
            d.checked_add(time::Duration::microseconds(
                (days.fract() * 86_400_000_000.).round_ties_even() as i64,
            ))
        })
        .filter(|d| d.year() > 0)
        .ok_or("date value out of range")?;
    let mut s = format!(
        "{} {:02}:{:02}:{:02}",
        d.date(),
        d.hour(),
        d.minute(),
        d.second()
    );
    if d.microsecond() > 0 {
        s += &format!(".{:06}", d.microsecond())
    }
    Ok(s)
}
fn column(mut n: usize) -> String {
    let mut col = String::new();
    while n > 0 {
        n -= 1;
        col.insert(0, (65 + (n % 26) as u8) as char);
        n /= 26;
    }
    col
}
fn workbook(a: &mut Archive, names: &Names, out: &mut Output) -> Result<()> {
    let pool = rusqlite::Connection::open("")?;
    pool.execute_batch(
        "PRAGMA cache_size=-2048;CREATE TABLE s(id INTEGER PRIMARY KEY,value TEXT);BEGIN",
    )?;
    if names.contains("xl/sharedStrings.xml") {
        let mut put = pool.prepare("INSERT INTO s VALUES(?,?)")?;
        let mut id = 0;
        parse(a, "xl/sharedStrings.xml", "si", |n| {
            put.execute((id, n.runs()))?;
            id += 1;
            Ok(())
        })?;
    }
    pool.execute_batch("COMMIT")?;
    let mut get = pool.prepare("SELECT value FROM s WHERE id=?")?;
    let mut epoch = false;
    let mut sheets = Vec::new();
    if names.contains("xl/workbook.xml") {
        let doc = root(a, "xl/workbook.xml")?;
        let map = rels(a, "xl", "workbook.xml")?;
        for n in doc.walk() {
            if n.tag == "workbookPr" && matches!(n.a("date1904"), "1" | "true") {
                epoch = true
            }
            if n.tag == "sheet" {
                let id = n.a("r:id");
                let path = map
                    .get(id)
                    .filter(|p| names.contains(*p))
                    .ok_or_else(|| format!("missing worksheet relationship: {id}"))?;
                sheets.push((
                    n.attrs
                        .get("name")
                        .cloned()
                        .unwrap_or_else(|| "工作表".into()),
                    path.clone(),
                ))
            }
        }
    } else {
        for path in numbered(names, "xl/worksheets/sheet") {
            sheets.push((path[14..path.len() - 4].to_owned(), path))
        }
    }
    let dates = date_styles(a, names)?;
    if sheets.is_empty() {
        out.issue("workbook_has_no_worksheets")?;
        for value in pool
            .prepare("SELECT value FROM s ORDER BY id")?
            .query_map([], |r| r.get::<_, String>(0))?
        {
            out.block("共享字符串（工作表缺失）", value?)?;
        }
    }
    for (sheet, path) in sheets {
        let mut headers = HashMap::<String, String>::new();
        let mut count = 0;
        parse(a, &path, "row", |row| {
            count += 1;
            let num = row
                .attrs
                .get("r")
                .cloned()
                .unwrap_or_else(|| count.to_string());
            let mut values = vec![];
            let mut bytes = 0;
            for (i, cell) in row.kids("c").enumerate() {
                let addr = cell
                    .attrs
                    .get("r")
                    .cloned()
                    .unwrap_or_else(|| format!("{}{num}", column(i + 1)));
                let col = addr
                    .chars()
                    .filter(|c| !c.is_ascii_digit())
                    .collect::<String>();
                let raw = cell.leaf("v");
                let v = match cell.a("t") {
                    "s" if !raw.is_empty() => match raw.parse::<i64>() {
                        Ok(id) => match get.query_row([id], |r| r.get::<_, String>(0)) {
                            Ok(v) => Ok(v),
                            Err(rusqlite::Error::QueryReturnedNoRows) => {
                                Err(format!("shared string index out of bounds: {raw}"))
                            }
                            Err(e) => return Err(e.into()),
                        },
                        Err(e) => Err(e.to_string()),
                    },
                    "inlineStr" => Ok(cell.runs()),
                    "b" => Ok(if raw == "1" { "TRUE" } else { "FALSE" }.into()),
                    _ if raw.is_empty() && cell.kids("f").next().is_some() => {
                        Ok(format!("={}（未提供缓存值）", cell.leaf("f")))
                    }
                    "" | "n"
                        if !raw.is_empty() && dates.contains(&cell.a("s").parse().unwrap_or(0)) =>
                    {
                        date(raw, epoch)
                    }
                    _ => Ok(raw.into()),
                };
                let value = match v {
                    Ok(v) => v,
                    Err(e) => {
                        out.issue(format!("cell_format_unresolved:{sheet}!{addr}:{e}"))?;
                        format!("{raw}（原始单元格值，格式解析失败）")
                    }
                };
                bytes += value.len();
                if bytes > 16 * 1024 * 1024 {
                    return Err("row limit".into());
                }
                if !value.is_empty() {
                    values.push((col, addr, value));
                }
            }
            let header = headers.is_empty() && values.len() >= 2;
            let mut parts = vec![];
            for (col, addr, value) in values {
                let mut label = String::new();
                if header {
                    headers.insert(col, short(&value));
                } else if let Some(v) = headers.get(&col) {
                    label = format!(" ({v})")
                }
                parts.push(format!("{addr}{label}: {value}"))
            }
            if !parts.is_empty() {
                out.block(format!("工作表:{sheet} 行{num}"), parts.join(" | "))?
            }
            Ok(())
        })?;
    }
    Ok(())
}
pub fn read(file: File, kind: &str, out: &mut Output) -> Result<()> {
    let mut archive = Archive::new(file)?;
    if archive.len() > MAX_ARCHIVE_ENTRIES {
        return Err("archive_entry_limit".into());
    }
    REMAINING_XML_BUDGET.with(|b| b.set(ARCHIVE_XML_BUDGET));
    let names: Names = archive
        .file_names()
        .map(|v| v.map(|s| s.into_owned()))
        .collect::<std::result::Result<_, _>>()?;
    if names.len() != archive.len() {
        return Err("duplicate archive entries".into());
    }
    match kind {
        "docx" => docx(&mut archive, &names, out),
        "xlsx" => workbook(&mut archive, &names, out),
        "pptx" => slides(&mut archive, &names, out),
        "odf" => {
            out.issue("odf:paragraph_locations_only")?;
            let mut i = 0;
            parse(&mut archive, "content.xml", "odf", |n| {
                let mut s = String::new();
                n.all(&mut s);
                if !s.trim().is_empty() {
                    i += 1;
                    out.block(format!("ODF 段落 {i}"), s)?
                }
                Ok(())
            })
        }
        _ => Err("unknown format".into()),
    }
}
// xlrd remains the BIFF codec. Reconstruct visible cell labels only; never
// include cached workbook strings which are not referenced from a sheet.
pub fn biff_row(v: &serde_json::Value) -> Option<serde_json::Value> {
    let num = v["row"].as_u64()?;
    let mut headers = v["headers"].as_object()?.clone();
    let cells = v["cells"].as_array()?;
    let header = headers.is_empty() && cells.len() >= 2;
    let mut parts = Vec::new();
    for cell in cells {
        let col = cell[0].as_u64()? as usize;
        let value = cell[1].as_str()?;
        let mut label = String::new();
        if header {
            headers.insert(col.to_string(), short(value).into());
        } else if let Some(text) = headers.get(&col.to_string()).and_then(|h| h.as_str()) {
            if !text.is_empty() {
                label = format!(" ({text})")
            }
        }
        parts.push(format!("{}{num}{label}: {value}", column(col)));
    }
    Some(serde_json::json!([headers, parts.join(" | ")]))
}
