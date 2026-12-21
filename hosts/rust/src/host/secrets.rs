// `bar.secret(name)` (api.md, "Secrets"): the keyring's secret, else the file
// `<config>/secrets/<name>`, which only its owner may read. A secret's value is never logged or
// put in an error.
use std::fs::File;
use std::io::{self, Read};
use std::os::unix::fs::PermissionsExt;
use std::path::{Path, PathBuf};
use std::rc::Rc;

use super::keyring::Keyring;
use crate::engine::HostError;
use crate::io::pool;

/// `name`'s secret, from `keyring` (when there is one) or `dir/secrets/name`; `None` when neither
/// has it. A keyring that failed, with no file to fall back on, is an error: the secret may be
/// there.
pub(crate) async fn lookup(
    keyring: Option<Rc<dyn Keyring>>,
    dir: PathBuf,
    name: String,
) -> Result<Option<String>, HostError> {
    check_name(&name)?;
    let mut keyring_error = None;
    if let Some(keyring) = keyring {
        match keyring.lookup(&name).await {
            Ok(Some(secret)) => return Ok(Some(secret)),
            Ok(None) => {}
            Err(e) => {
                log::debug!(target: "secret", "keyring: {e}; trying the file");
                keyring_error = Some(e);
            }
        }
    }
    match read_secret_file(dir, name).await? {
        None => keyring_error.map_or(Ok(None), |e| Err(HostError::failed(format!("secret: {e}")))),
        found => Ok(found),
    }
}

async fn read_secret_file(dir: PathBuf, name: String) -> Result<Option<String>, HostError> {
    let path = dir.join("secrets").join(&name);
    let read = pool::run(move || read_file(&path).map_err(|e| e.message(&path))).await;
    read.map_err(|e| HostError::failed(format!("secret: reading the file failed: {e}")))?
        .map_err(HostError::failed)
}

/// A name is one path component: no folders, no `..`.
pub fn check_name(name: &str) -> Result<(), HostError> {
    let plain = !name.is_empty() && name != "." && name != ".." && !name.contains(['/', '\0']);
    if plain { Ok(()) } else { Err(HostError::failed(format!("secret: bad name {name:?}"))) }
}

enum FileError {
    Open(u32),
    Io(io::Error),
}

impl FileError {
    fn message(&self, path: &Path) -> String {
        let path = path.display();
        match self {
            Self::Open(mode) => {
                format!("secret: {path} is readable by others (mode {mode:o}); chmod 600 it")
            }
            Self::Io(e) => format!("secret: {path}: {e}"),
        }
    }
}

// The file's text without its last line break, or `None` when there's no file; checked through
// the open file, so a file swapped in after the check isn't read.
fn read_file(path: &Path) -> Result<Option<String>, FileError> {
    let mut file = match File::open(path) {
        Ok(file) => file,
        Err(e) if e.kind() == io::ErrorKind::NotFound => return Ok(None),
        Err(e) => return Err(FileError::Io(e)),
    };
    let mode = file.metadata().map_err(FileError::Io)?.permissions().mode() & 0o777;
    if mode & 0o077 != 0 {
        return Err(FileError::Open(mode));
    }
    let mut text = String::new();
    file.read_to_string(&mut text).map_err(FileError::Io)?;
    let end = text.trim_end_matches(['\n', '\r']).len();
    text.truncate(end);
    Ok(Some(text))
}

#[cfg(test)]
#[path = "secrets_tests.rs"]
mod tests;
