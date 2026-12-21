// The import boundary of the built-ins (builtins.md, "Decisions"): a file in `js/builtins/`
// imports only from `lunebar/api.js` (the public API) and other files inside `js/builtins/`
// (except `js/builtins/dropdowns.js`, which is the API's own option-checked wrapper over them).
use std::fs;
use std::path::{Path, PathBuf};

/// The modules a file's `import ... from '...'` and `export ... from '...'` statements name.
fn imports(source: &str) -> Vec<String> {
    let mut found = Vec::new();
    let mut statement = false;
    for line in source.lines() {
        let line = line.trim_start();
        if line.starts_with("import ") || line.starts_with("export ") {
            statement = true;
        }
        if !statement {
            continue;
        }
        let quoted = line.split_once("from '").or_else(|| line.split_once("import '"));
        if let Some((_, rest)) = quoted
            && let Some((module, _)) = rest.split_once('\'')
        {
            found.push(module.to_owned());
        }
        if line.ends_with(';') {
            statement = false;
        }
    }
    found
}

fn collect_js(dir: &Path, out: &mut Vec<PathBuf>) {
    for entry in fs::read_dir(dir).expect("builtins directory").flatten() {
        let path = entry.path();
        if path.is_dir() {
            collect_js(&path, out);
        } else if path.extension().and_then(|e| e.to_str()) == Some("js") {
            out.push(path);
        }
    }
}

fn allowed(builtins_dir: &Path, file: &Path, module: &str) -> bool {
    let parent = file.parent().expect("file has parent");
    let resolved = normalize(&parent.join(module));
    let api = normalize(&builtins_dir.join("../lunebar/api.js"));
    resolved == api || resolved.starts_with(normalize(builtins_dir))
}

fn normalize(path: &Path) -> PathBuf {
    let mut out = PathBuf::new();
    for comp in path.components() {
        match comp {
            std::path::Component::CurDir => {}
            std::path::Component::ParentDir => {
                out.pop();
            }
            c => out.push(c),
        }
    }
    out
}

#[test]
fn builtins_import_only_the_public_api() {
    let js_dir = std::env::var_os("LUNEBAR_JS_DIR")
        .map(PathBuf::from)
        .unwrap_or_else(|| Path::new(env!("CARGO_MANIFEST_DIR")).join("../../js"));
    let dir = js_dir.join("builtins");
    let mut files = Vec::new();
    collect_js(&dir, &mut files);
    files.sort();
    let mut wrong = Vec::new();
    for path in files {
        let rel = path.strip_prefix(&dir).expect("under builtins");
        // `dropdowns.js` is the public API's option-checked wrapper (`bar.dropdowns`).
        if rel == Path::new("dropdowns.js") {
            continue;
        }
        let source = fs::read_to_string(&path).expect("a built-in's source");
        for module in imports(&source).into_iter().filter(|m| !allowed(&dir, &path, m)) {
            wrong.push(format!("{}: {module}", rel.display()));
        }
    }
    assert!(wrong.is_empty(), "built-ins importing past the public API:\n{}", wrong.join("\n"));
}

#[test]
fn imports_are_read_from_one_and_several_lines() {
    let source = "import { a } from '../a.js';\nimport {\n    b,\n} from './b.js';\n// from 'c'\n";
    assert_eq!(imports(source), ["../a.js", "./b.js"]);
}
