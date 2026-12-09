use std::fs;
use std::os::unix::fs::PermissionsExt;

use futures_util::future::LocalBoxFuture;
use gtk::glib;

use super::*;
use crate::testing::{on_main_context, temp_dir};

struct FakeKeyring(Result<Option<&'static str>, &'static str>);

impl Keyring for FakeKeyring {
    fn lookup(&self, _: &str) -> LocalBoxFuture<'static, Result<Option<String>, String>> {
        let answer = self.0.map(|s| s.map(String::from)).map_err(String::from);
        Box::pin(async move { answer })
    }
}

fn write_secret(dir: &Path, name: &str, text: &str, mode: u32) {
    let folder = dir.join("secrets");
    fs::create_dir_all(&folder).unwrap();
    let path = folder.join(name);
    fs::write(&path, text).unwrap();
    fs::set_permissions(&path, fs::Permissions::from_mode(mode)).unwrap();
}

fn look_up(keyring: Option<FakeKeyring>, dir: &Path, name: &str) -> Result<Option<String>, String> {
    let (dir, name) = (dir.to_owned(), name.to_owned());
    on_main_context(move || {
        let keyring = keyring.map(|k| Rc::new(k) as Rc<dyn Keyring>);
        glib::MainContext::default().block_on(lookup(keyring, dir, name)).map_err(|e| e.message)
    })
}

#[test]
fn the_keyring_comes_first() {
    let dir = temp_dir();
    write_secret(dir.path(), "token", "from-file", 0o600);
    let found = look_up(Some(FakeKeyring(Ok(Some("from-keyring")))), dir.path(), "token");
    assert_eq!(found.unwrap().as_deref(), Some("from-keyring"));
}

#[test]
fn the_file_when_the_keyring_has_none_or_fails() {
    let dir = temp_dir();
    write_secret(dir.path(), "token", "from-file\n", 0o600);
    for keyring in [None, Some(FakeKeyring(Ok(None))), Some(FakeKeyring(Err("no service")))] {
        assert_eq!(look_up(keyring, dir.path(), "token").unwrap().as_deref(), Some("from-file"));
    }
}

#[test]
fn a_file_others_can_read_is_refused_without_its_value() {
    let dir = temp_dir();
    write_secret(dir.path(), "token", "hunter2", 0o640);
    let error = look_up(None, dir.path(), "token").unwrap_err();
    assert!(error.contains("readable by others"), "{error}");
    assert!(!error.contains("hunter2"), "{error}");
}

#[test]
fn an_unset_secret_is_none() {
    let dir = temp_dir();
    for keyring in [None, Some(FakeKeyring(Ok(None)))] {
        assert_eq!(look_up(keyring, dir.path(), "token"), Ok(None));
    }
}

#[test]
fn a_failed_keyring_without_a_file_is_an_error() {
    let dir = temp_dir();
    let error = look_up(Some(FakeKeyring(Err("no service"))), dir.path(), "token").unwrap_err();
    assert!(error.contains("no service"), "{error}");
}

#[test]
fn names_are_one_path_component() {
    let dir = temp_dir();
    write_secret(dir.path(), "token", "x", 0o600);
    for name in ["", ".", "..", "../secrets/token", "a/b"] {
        let error = look_up(Some(FakeKeyring(Ok(Some("x")))), dir.path(), name).unwrap_err();
        assert!(error.contains("bad name"), "{name}: {error}");
    }
}
