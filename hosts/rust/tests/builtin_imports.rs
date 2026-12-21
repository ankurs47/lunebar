// The import boundary of the built-ins (builtins.md, "Decisions"): a file in
// js/lunebar/builtins/ imports only from `../index.js`, the public API, and other built-in files.
use std::fs;
use std::path::Path;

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

fn allowed(module: &str) -> bool {
    module == "../index.js" || (module.starts_with("./") && !module[2..].contains('/'))
}

#[test]
fn builtins_import_only_the_public_api() {
    let js_dir = std::env::var_os("LUNEBAR_JS_DIR")
        .map(std::path::PathBuf::from)
        .unwrap_or_else(|| Path::new(env!("CARGO_MANIFEST_DIR")).join("../../js"));
    let dir = js_dir.join("lunebar/builtins");
    let mut wrong = Vec::new();
    for entry in fs::read_dir(&dir).expect("the built-ins' folder").flatten() {
        let name = entry.file_name().to_string_lossy().into_owned();
        let source = fs::read_to_string(entry.path()).expect("a built-in's source");
        for module in imports(&source).into_iter().filter(|m| !allowed(m)) {
            wrong.push(format!("{name}: {module}"));
        }
    }
    assert!(wrong.is_empty(), "built-ins importing past the public API:\n{}", wrong.join("\n"));
}

#[test]
fn imports_are_read_from_one_and_several_lines() {
    let source = "import { a } from '../a.js';\nimport {\n    b,\n} from './b.js';\n// from 'c'\n";
    assert_eq!(imports(source), ["../a.js", "./b.js"]);
}
