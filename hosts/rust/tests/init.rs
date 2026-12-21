// `lunebar init` through the real binary: the starter config it writes loads, as `lunebar check`
// loads it.
use std::path::Path;
use std::process::{Command, Output};

fn lunebar(args: &[&str], dir: &Path) -> Output {
    let bin = std::env::var("LUNEBAR_BIN").unwrap_or_else(|_| env!("CARGO_BIN_EXE_lunebar").into());
    Command::new(bin).args(args).arg(dir).output().expect("the binary runs")
}

#[test]
fn the_starter_config_loads() {
    let dir = tempfile::tempdir().expect("a temp dir");
    let init = lunebar(&["init"], dir.path());
    assert!(init.status.success(), "{}", String::from_utf8_lossy(&init.stderr));
    let check = lunebar(&["check"], dir.path());
    assert!(
        check.status.success(),
        "{}{}",
        String::from_utf8_lossy(&check.stdout),
        String::from_utf8_lossy(&check.stderr)
    );
}

#[test]
fn a_folder_that_cant_be_written_fails_naming_the_file() {
    let dir = tempfile::tempdir().expect("a temp dir");
    let file = dir.path().join("file");
    std::fs::write(&file, "").expect("a file");
    let init = lunebar(&["init"], &file);
    assert_eq!(init.status.code(), Some(1));
    assert!(String::from_utf8_lossy(&init.stderr).contains("file/init.js"));
}
