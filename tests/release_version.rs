// tools/ci/release-version.sh: the release version is SemVer and the spec agrees with Cargo.toml.
// CI runs the script on the real files; these tests run it on made-up ones.
use std::path::Path;
use std::process::{Command, Output};

fn check(cargo_version: &str, spec_version: &str) -> Output {
    let dir = tempfile::tempdir().expect("temp dir");
    let cargo = dir.path().join("Cargo.toml");
    let spec = dir.path().join("lunebar.spec");
    std::fs::write(
        &cargo,
        format!("[package]\nname = \"lunebar\"\nversion = \"{cargo_version}\"\n"),
    )
    .expect("write Cargo.toml");
    std::fs::write(&spec, format!("Name: lunebar\nVersion:        {spec_version}\n"))
        .expect("write spec");
    run(&[&cargo, &spec])
}

fn run(args: &[&Path]) -> Output {
    let script = Path::new(env!("CARGO_MANIFEST_DIR")).join("tools/ci/release-version.sh");
    Command::new(script).args(args).output().expect("run release-version.sh")
}

fn accepts(version: &str) {
    let spec = version.replacen('-', "~", 1);
    let output = check(version, &spec);
    assert!(
        output.status.success(),
        "{version} rejected: {}",
        String::from_utf8_lossy(&output.stderr)
    );
    assert_eq!(String::from_utf8_lossy(&output.stdout).trim(), version);
}

fn rejects(version: &str) {
    let output = check(version, &version.replacen('-', "~", 1));
    assert!(!output.status.success(), "{version} accepted");
    assert!(
        String::from_utf8_lossy(&output.stderr).contains("not SemVer"),
        "{version}: wrong error"
    );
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
        "1.2.3-alpha-1",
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

#[test]
fn rejects_a_spec_that_disagrees() {
    for (cargo, spec) in
        [("1.2.3", "1.2.4"), ("1.2.3-rc.1", "1.2.3-rc.1"), ("1.2.3-rc.1", "1.2.3"), ("1.2.3", "")]
    {
        let output = check(cargo, spec);
        assert!(!output.status.success(), "{cargo} against spec {spec:?} accepted");
        assert!(
            String::from_utf8_lossy(&output.stderr).contains("but"),
            "{cargo}/{spec:?}: wrong error"
        );
    }
}

#[test]
fn the_repository_versions_agree() {
    let output = run(&[]);
    assert!(output.status.success(), "{}", String::from_utf8_lossy(&output.stderr));
}
