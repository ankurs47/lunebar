// `bar.secret(name)` (api.md, "Secrets"): the keyring's secret, else the file
// `<config>/secrets/<name>`, which only its owner may read. A secret's value is never logged or
// put in an error.
use std::fs::File;
use std::io::{self, Read};
use std::os::unix::fs::PermissionsExt;
use std::path::{Path, PathBuf};
use std::rc::Rc;

use super::keyring::Keyring;
use super::pool;
use crate::engine::HostError;

/// `name`'s secret, from `keyring` (when there is one) or `dir/secrets/name`.
pub(crate) async fn lookup(
    keyring: Option<Rc<dyn Keyring>>,
    dir: PathBuf,
    name: String,
) -> Result<String, HostError> {
    check_name(&name)?;
    if let Some(keyring) = keyring {
        match keyring.lookup(&name).await {
            Ok(Some(secret)) => return Ok(secret),
            Ok(None) => {}
            Err(e) => log::debug!(target: "secret", "keyring: {e}; trying the file"),
        }
    }
    let path = dir.join("secrets").join(&name);
    let read = pool::run(move || read_file(&path).map_err(|e| e.message(&name, &path))).await;
    read.map_err(|_| HostError::failed("secret: reading the file panicked"))?
        .map_err(HostError::failed)
}

/// A name is one path component: no folders, no `..`.
pub fn check_name(name: &str) -> Result<(), HostError> {
    let plain = !name.is_empty() && name != "." && name != ".." && !name.contains(['/', '\0']);
    if plain { Ok(()) } else { Err(HostError::failed(format!("secret: bad name {name:?}"))) }
}

enum FileError {
    Missing,
    Open(u32),
    Io(io::Error),
}

impl FileError {
    fn message(&self, name: &str, path: &Path) -> String {
        let path = path.display();
        match self {
            Self::Missing => format!("secret: no {name:?} in the keyring or {path}"),
            Self::Open(mode) => {
                format!("secret: {path} is readable by others (mode {mode:o}); chmod 600 it")
            }
            Self::Io(e) => format!("secret: {path}: {e}"),
        }
    }
}

// The file's text without its last line break; checked through the open file, so a file swapped
// in after the check isn't read.
fn read_file(path: &Path) -> Result<String, FileError> {
    let mut file = File::open(path).map_err(|e| match e.kind() {
        io::ErrorKind::NotFound => FileError::Missing,
        _ => FileError::Io(e),
    })?;
    let mode = file.metadata().map_err(FileError::Io)?.permissions().mode() & 0o777;
    if mode & 0o077 != 0 {
        return Err(FileError::Open(mode));
    }
    let mut text = String::new();
    file.read_to_string(&mut text).map_err(FileError::Io)?;
    let end = text.trim_end_matches(['\n', '\r']).len();
    text.truncate(end);
    Ok(text)
}

#[cfg(test)]
#[path = "secrets_tests.rs"]
mod tests;
