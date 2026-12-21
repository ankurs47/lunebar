// tools/ci/release-version.sh: the release version is SemVer, and Cargo.toml, the spec and
// Cargo.lock agree. `cargo test` in CI runs it on the real files; the other tests run it on
// made-up ones.
use std::path::Path;
use std::process::{Command, Output};

fn check(cargo_version: &str, spec_version: &str, lock_version: &str) -> Output {
    let dir = tempfile::tempdir().expect("temp dir");
    let cargo = dir.path().join("Cargo.toml");
    let spec = dir.path().join("lunebar.spec");
    let lock = dir.path().join("Cargo.lock");
    std::fs::write(
        &cargo,
        format!("[package]\nname = \"lunebar\"\nversion = \"{cargo_version}\"\n"),
    )
    .expect("write Cargo.toml");
    std::fs::write(&spec, format!("Name: lunebar\nVersion:        {spec_version}\n"))
        .expect("write spec");
    // Another package first, so the script has to pick lunebar's entry.
    std::fs::write(
        &lock,
        format!(
            "[[package]]\nname = \"other\"\nversion = \"9.9.9\"\n\n\
             [[package]]\nname = \"lunebar\"\nversion = \"{lock_version}\"\n"
        ),
    )
    .expect("write Cargo.lock");
    run(&[&cargo, &spec, &lock])
}

fn run(args: &[&Path]) -> Output {
    let root = std::env::var_os("LUNEBAR_ROOT")
        .map(std::path::PathBuf::from)
        .unwrap_or_else(|| Path::new(env!("CARGO_MANIFEST_DIR")).join("../.."));
    let script = root.join("tools/ci/release-version.sh");
    Command::new(script).args(args).output().expect("run release-version.sh")
}

fn stderr(output: &Output) -> String {
    String::from_utf8_lossy(&output.stderr).into_owned()
}

fn accepts(version: &str) {
    // RPM's spelling of a pre-release.
    let output = check(version, &version.replacen('-', "~", 1), version);
    assert!(output.status.success(), "{version} rejected: {}", stderr(&output));
    assert_eq!(String::from_utf8_lossy(&output.stdout).trim(), version);
}

fn rejects(version: &str) {
    let output = check(version, &version.replacen('-', "~", 1), version);
    assert!(!output.status.success(), "{version} accepted");
    assert!(stderr(&output).contains("not SemVer"), "{version}: wrong error");
}

#[test]
fn accepts_semver_versions() {
    for version in [
        "0.0.1",
        "0.1.0",
        "1.0.0",
        "10.20.30",
        "1.2.3-rc.1",
        "1.2.3-alpha",
        "1.2.3-0.3.7",
        "1.2.3-x.7.z.92",
        "1.0.0-0A.is.legal",
    ] {
        accepts(version);
    }
}

#[test]
fn rejects_versions_that_are_not_semver() {
    for version in [
        "1",
        "1.2",
        "1.2.3.4",
        "v1.2.3",
        "01.2.3",
        "1.02.3",
        "1.2.03",
        "-1.2.3",
        "1.2.3-",
        "1.2.3-01",
        "1.2.3-rc..1",
        "1.2.3-rc.",
        "1.2.3-rc_1",
        "1.2.3+build.5",
        "1.2.3-rc.1+build.5",
        "",
    ] {
        rejects(version);
    }
}

// SemVer allows "-" inside an identifier, but RPM's Version can't hold it, and "alpha-1" and
// "alpha.1" would both become "alpha~1".
#[test]
fn rejects_hyphens_in_pre_release_identifiers() {
    for version in ["1.2.3-alpha-1", "1.2.3-rc.1-2", "1.2.3--"] {
        rejects(version);
    }
}

#[test]
fn rejects_a_spec_that_disagrees() {
    for (cargo, spec) in
        [("1.2.3", "1.2.4"), ("1.2.3-rc.1", "1.2.3-rc.1"), ("1.2.3-rc.1", "1.2.3"), ("1.2.3", "")]
    {
        let output = check(cargo, spec, cargo);
        assert!(!output.status.success(), "{cargo} against spec {spec:?} accepted");
        assert!(stderr(&output).contains("lunebar.spec"), "{cargo}/{spec:?}: wrong error");
    }
}

// cargo vendor --locked, which the Copr build runs, fails on a lock that wasn't bumped.
#[test]
fn rejects_a_lock_that_was_not_bumped() {
    let output = check("1.2.3", "1.2.3", "1.2.2");
    assert!(!output.status.success(), "stale Cargo.lock accepted");
    assert!(stderr(&output).contains("Cargo.lock"), "wrong error: {}", stderr(&output));
}

#[test]
fn the_repository_versions_agree() {
    let output = run(&[]);
    assert!(output.status.success(), "{}", stderr(&output));
}
