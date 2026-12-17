//! Stateless decisions. Only the supervisor owns child processes and locks.
//! A lost response can therefore be recomputed without re-running a stage.
use serde_json::{json, Value};

pub fn schedule(input: &Value) -> Option<Value> {
    let mut stages = match input["mode"].as_str()? {
        "full" => vec!["manifest", "text"],
        "manifest" => vec!["manifest"],
        "text" => vec!["text"],
        "ocr" => vec![],
        "retry" => vec!["retry"],
        _ => return None,
    };
    if input["mode"] == "ocr"
        || (matches!(input["mode"].as_str()?, "full" | "text") && input["ocr"].as_bool()?)
    {
        if input["cloud"].as_bool()? {
            stages.push("cloud-ocr");
        }
        stages.push("ocr");
    }
    // Only accept a successfully reaped prefix from this run. A historical
    // stage name cannot authorize skipping an inventory or a changed source.
    let done = input["completed"].as_array()?;
    if done.len() > stages.len()
        || done
            .iter()
            .zip(&stages)
            .any(|(a, b)| a.as_str() != Some(*b))
    {
        return None;
    }
    let pending = &stages[done.len()..];
    let active = &input["active"];
    if !active.is_null() && (pending.is_empty() || active != pending[0]) {
        return None;
    }
    let free = if input["available"].is_null() {
        u64::MAX
    } else {
        input["available"].as_u64()?
    };
    let cap = input["memory"].as_u64()?.clamp(512, 8192);
    let floor = if active.is_null() { 384 } else { 256 };
    let action = if input["cancel"].as_bool()? {
        "cancel"
    } else if pending.is_empty() {
        "done"
    } else if free < floor {
        "pressure"
    } else if active.is_null() {
        "start"
    } else {
        "wait"
    };
    // The per-process address-space cap and the physical reserve are distinct.
    // Share CPU slots only within one stage. OCR subprocesses remain serial.
    let threads = input["threads"]
        .as_u64()?
        .clamp(1, 4)
        .min(input["cpus"].as_u64()?.max(1))
        .min((cap / 256).max(1))
        .min((free.saturating_sub(256) / 256).max(1));
    Some(
        json!({"action":action, "pending":pending, "memory":cap, "threads":threads, "floor":floor}),
    )
}

/// Recover a bounded chunk of a JSONL journal. Ordered collection preserves
/// last-record-wins, even across chunks. The caller re-stats each path later.
pub fn recover(lines: &Value) -> Option<Value> {
    use rayon::prelude::*;
    let lines = lines.as_array()?;
    if lines.len() > 256 {
        return None;
    }
    let items: Vec<_> = lines
        .par_iter()
        .filter_map(|line| {
            let mut row: Value = serde_json::from_str(line.as_str()?).ok()?;
            if row["kind"] != "entry" || row["item"]["path"].as_str()?.is_empty() {
                return None;
            }
            Some(row["item"].take())
        })
        .collect();
    Some(Value::Array(items))
}
