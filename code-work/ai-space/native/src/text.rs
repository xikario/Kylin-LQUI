pub(crate) fn space(c: char) -> bool {
    c.is_whitespace() || ('\u{1c}'..='\u{1f}').contains(&c)
}
pub(crate) fn han(c: char) -> bool {
    ('\u{3400}'..='\u{9fff}').contains(&c)
}
pub(crate) fn fts(text: &str) -> String {
    let mut out = String::with_capacity(text.len());
    let mut pending = false;
    for c in text.chars() {
        if space(c) {
            pending = true;
            continue;
        }
        if (pending || han(c)) && !out.is_empty() {
            out.push(' ');
        }
        out.push(c);
        pending = han(c);
    }
    out
}
