// A stylesheet's `@import`s, followed through local files, so a change to any of them reloads it.
use std::path::{Path, PathBuf};

/// The targets of `css`'s `@import` rules as written: `@import "a.css";`, `url(a.css)`,
/// `url('a.css')`. Rules inside comments don't count.
fn import_targets(css: &str) -> Vec<String> {
    let text = strip_comments(css);
    let mut found = Vec::new();
    let mut rest = text.as_str();
    while let Some(at) = rest.find("@import") {
        rest = rest[at + "@import".len()..].trim_start();
        let inner = rest.strip_prefix("url(").map_or(rest, str::trim_start);
        let target = match inner.chars().next() {
            Some(q @ ('"' | '\'')) => inner[1..].split(q).next(),
            _ => inner
                .split(|c: char| c.is_whitespace() || matches!(c, '"' | '\'' | ')' | ';'))
                .next(),
        };
        if let Some(t) = target.filter(|t| !t.is_empty()) {
            found.push(t.to_owned());
        }
    }
    found
}

fn strip_comments(css: &str) -> String {
    let mut out = String::with_capacity(css.len());
    let mut rest = css;
    while let Some(start) = rest.find("/*") {
        out.push_str(&rest[..start]);
        rest = rest[start + 2..].find("*/").map_or("", |end| &rest[start + 2 + end + 2..]);
    }
    out.push_str(rest);
    out
}

/// `path` and every local file it imports, directly or through others, each once; files that can't
/// be read are included (creating one should reload), not followed.
pub(super) fn import_closure(path: &Path) -> Vec<PathBuf> {
    let mut files = Vec::new();
    add_with_imports(path, &mut files);
    files
}

fn add_with_imports(path: &Path, files: &mut Vec<PathBuf>) {
    if files.iter().any(|f| f == path) {
        return;
    }
    files.push(path.to_owned());
    let Ok(text) = std::fs::read_to_string(path) else { return };
    let folder = path.parent().unwrap_or(Path::new("/"));
    for target in import_targets(&text) {
        if !target.contains("://") {
            let resolved = crate::engine::normalize(&folder.join(target).to_string_lossy());
            add_with_imports(Path::new(&resolved), files);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::testing::TempDir;

    #[test]
    fn import_forms_and_comments() {
        let css = r#"@import "a.css"; @import url(b.css); @import url( 'c.css' );
            /* @import "hidden.css"; */ @import 'd.css' screen;"#;
        assert_eq!(import_targets(css), ["a.css", "b.css", "c.css", "d.css"]);
        assert!(import_targets("/* unterminated @import 'x.css';").is_empty());
    }

    #[test]
    fn the_closure_follows_local_imports_once() {
        let dir = TempDir::new();
        let p = |n: &str| dir.path().join(n);
        std::fs::create_dir(p("sub")).unwrap();
        std::fs::write(
            p("theme.css"),
            r#"@import "sub/size.css"; @import "missing.css"; @import url(https://x/y.css);"#,
        )
        .unwrap();
        std::fs::write(p("sub/size.css"), r#"@import "../theme.css";"#).unwrap();
        assert_eq!(
            import_closure(&p("theme.css")),
            [p("theme.css"), p("sub/size.css"), p("missing.css")]
        );
    }
}
