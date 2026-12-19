//! Pure operations on the public search result protocol and storage budgets.
use crate::space;
use serde_json::{json, Value};
use sha2::{Digest, Sha256};
pub fn hash(path: &str) -> Option<Value> {
    let mut f = crate::extract::regular(path).ok()?;
    let mut h = Sha256::new();
    std::io::copy(&mut f, &mut h).ok()?;
    Some(json!(format!("{:x}", h.finalize())))
}
pub fn quota(v: &Value) -> Option<Value> {
    let free = v[0].as_u64()?;
    let required = v[1].as_u64()?;
    let reserve = v[2].as_u64()?;
    let cap = v[3].as_u64()?;
    Some(json!(if required > cap {
        "quota"
    } else if free.saturating_sub(required) < reserve || free < required {
        "reserve"
    } else {
        "ok"
    }))
}
pub fn fusion(v: &Value) -> Option<Value> {
    let mut ranks = vec![];
    for (i, row) in v.as_array()?.iter().enumerate() {
        ranks.push((
            row[0].as_bool()?,
            std::cmp::Reverse(row[1].as_i64()?),
            row[2].as_u64()?,
            i,
        ))
    }
    ranks.sort_unstable();
    Some(json!(ranks.iter().map(|r| r.3).collect::<Vec<_>>()))
}
fn snippet(s: &str, terms: &[&str]) -> String {
    let lower = s.to_ascii_lowercase();
    let first = terms
        .iter()
        .filter_map(|t| lower.find(&t.to_ascii_lowercase()))
        .min()
        .unwrap_or(0);
    let start = lower[..first].chars().count().saturating_sub(80);
    let mut out = String::new();
    if start != 0 {
        out.push('…')
    }
    out.extend(s.chars().skip(start).take(650));
    out
}
pub fn present(v: &Value) -> Option<Value> {
    let m = &v["library"];
    let mut out = vec![];
    let query = v["query"].as_str()?;
    let native = &v["hits"];
    let grams = native["grams"].as_array()?;
    let relaxed = native["relaxed"].as_bool()?;
    let segments = v["segments"].as_array()?;
    let terms = if grams.is_empty() { segments } else { grams };
    let limit = v["limit"].as_u64()? as usize;
    if limit == 0 {
        return Some(json!(out));
    }
    'outer: for (filename, key) in [(true, "titles"), (false, "bodies")] {
        for row in native[key].as_array()? {
            let name = row[2].as_str()?;
            let path = row[1].as_str()?;
            let doc = row[0].as_i64()?;
            let (chunk, state, digest, source) = if filename {
                (&row[6], &row[7], &row[8], &row[9])
            } else {
                (&row[11], &row[9], &row[10], &row[12])
            };
            let id = chunk.as_i64().unwrap_or(0);
            let version = if m["format"] == "legacy-sqlite" {
                format!(
                    "doc-{:x}",
                    Sha256::digest(format!("{path}\0{}", digest.as_str()?).as_bytes())
                )
            } else {
                m["version"].as_str()?.to_string()
            };
            let reference = format!(
                "aispace://{}/{version}/{doc}/{id}",
                m["library_id"].as_str()?
            );
            let mut hit = json!({"path":path,"originalPath":path,"name":name,"category":row[3],"modifiedMs":row[4],"size":row[5],"document_id":doc,"chunk_id":id,"library_id":m["library_id"],"library_version":version,"library_name":m["name"],"reference":reference,"sourceAvailability":source,"source_db":v["path"],"extractionStatus":state.as_str().filter(|s|!s.is_empty()).unwrap_or("legacy")});
            let fields = if filename {
                let body = !chunk.is_null();
                json!({"locator":"","snippet":if body{"文件名匹配 · 请读取库内正文核对"}else{"仅有文件名与元数据 · 当前库没有可用正文"},"hasBody":body,"ordinal":0,"matchedSegments":segments,"lowConfidence":false,"score":85,"relaxed":false,"match_scope":"filename"})
            } else {
                let text = row[8].as_str()?;
                // The Python adapter supplies Unicode casefold for non-ASCII letters where
                // lowercasing alone would change matching or character offsets.
                if name
                    .chars()
                    .chain(text.chars())
                    .any(|c| !c.is_ascii() && (c.is_uppercase() || c.is_lowercase()))
                {
                    return None;
                }
                let hay: String = name
                    .chars()
                    .chain(text.chars())
                    .filter(|c| !space(*c))
                    .map(|c| c.to_ascii_lowercase())
                    .collect();
                let matched: Vec<&str> = terms
                    .iter()
                    .filter_map(Value::as_str)
                    .filter(|t| hay.contains(&t.to_ascii_lowercase()))
                    .collect();
                if !grams.is_empty() && matched.len() < grams.len().div_ceil(2).max(2) {
                    continue;
                }
                let low = matched.is_empty();
                let score = if low {
                    30
                } else {
                    (40 + 50 * matched.len() / terms.len().max(1)
                        + if name.contains(query) { 5 } else { 0 })
                    .min(if relaxed { 90 } else { 99 })
                };
                let pieces: Vec<_> = if grams.is_empty() {
                    v["pieces"]
                        .as_array()?
                        .iter()
                        .filter_map(Value::as_str)
                        .collect()
                } else {
                    matched.clone()
                };
                json!({"locator":row[7],"ordinal":row[6],"snippet":snippet(text,&pieces),"matchedSegments":matched,"lowConfidence":low,"score":score,"relaxed":relaxed,"match_scope":"body"})
            };
            hit.as_object_mut()?.extend(fields.as_object()?.clone());
            out.push(hit);
            if out.len() >= limit {
                break 'outer;
            }
        }
    }
    Some(json!(out))
}
// The provider adapter keeps credentials and image data out of the worker.
pub fn cloud(v: &Value) -> Option<Value> {
    match v["op"].as_str()? {
        "candidate" => {
            let mut pages = vec![];
            for s in v["issues"].as_array()?.iter().filter_map(Value::as_str) {
                if s.starts_with("non_regular_source:")
                    || s.starts_with("unsupported container:")
                    || (s.starts_with("pdftotext failed") && s.contains("Incorrect password"))
                {
                    return Some(json!({"skip":true}));
                }
                if let Some(t) = s.strip_prefix("page_needs_ocr:") {
                    if let Ok(page) = t
                        .chars()
                        .take_while(char::is_ascii_digit)
                        .collect::<String>()
                        .parse::<u64>()
                    {
                        pages.push(page)
                    }
                }
            }
            Some(json!({"skip":false,"pages":pages}))
        }
        "admit" => {
            let limit = v["limit"].as_u64()?;
            Some(json!(limit == 0 || v["used"].as_u64()? < limit))
        }
        "response" => {
            let reply = &v["data"];
            let content = &reply["choices"][0]["message"]["content"];
            let text = if let Some(s) = content.as_str() {
                s.to_owned()
            } else {
                content
                    .as_array()?
                    .iter()
                    .filter(|r| r["type"] == "text")
                    .filter_map(|r| r["text"].as_str())
                    .collect::<Vec<_>>()
                    .join("\n")
            };
            let usage = &reply["usage"];
            let token = |k: &str| {
                if usage[k].is_null() {
                    Some(0)
                } else {
                    usage[k].as_u64()
                }
            };
            let p = token("prompt_tokens")?;
            let c = token("completion_tokens")?;
            let total = if usage.get("total_tokens").is_some() {
                token("total_tokens")?
            } else {
                p.checked_add(c)?
            };
            Some(json!([text.trim_matches(space), p, c, total]))
        }
        _ => None,
    }
}
