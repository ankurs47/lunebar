// Runs the standalone JS test runner (`tests/js/run.py`) against the Cargo-built binary (or
// `LUNEBAR_BIN` when set). Widget tests skip (exit 77) without a display; run them in headless
// Sway: `tools/bench/run.sh tests/js/run.py target/debug/lunebar`.
use std::path::Path;
use std::process::Command;

#[test]
fn js_suite() {
    let root = Path::new(env!("CARGO_MANIFEST_DIR"));
    let runner = root.join("tests/js/run.py");
    let binary =
        std::env::var("LUNEBAR_BIN").unwrap_or_else(|_| env!("CARGO_BIN_EXE_lunebar").into());
    let output =
        Command::new("python3").arg(&runner).arg(&binary).output().expect("tests/js/run.py runs");
    let stdout = String::from_utf8_lossy(&output.stdout);
    let stderr = String::from_utf8_lossy(&output.stderr);
    assert!(output.status.success(), "{stdout}{stderr}");
}
