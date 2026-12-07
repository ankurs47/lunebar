// One bar per Wayland display: an exclusive `flock` on `<display>.lock`, held for the process's
// life, with the holder's pid written in it (ipc.md, "Single instance and restarts").
use std::fs::{File, OpenOptions, TryLockError};
use std::io::{Seek, Write};
use std::path::Path;

/// The lock, held until dropped.
#[derive(Debug)]
pub struct InstanceLock {
    _file: File,
}

impl InstanceLock {
    /// The lock, or `None` when another process holds it.
    pub fn try_take(path: &Path) -> std::io::Result<Option<Self>> {
        use std::os::unix::fs::OpenOptionsExt;
        let mut file = OpenOptions::new()
            .read(true)
            .write(true)
            .create(true)
            .truncate(false)
            .mode(0o600)
            .open(path)?;
        match file.try_lock() {
            Ok(()) => {}
            Err(TryLockError::WouldBlock) => return Ok(None),
            Err(TryLockError::Error(e)) => return Err(e),
        }
        file.set_len(0)?;
        file.rewind()?;
        writeln!(file, "{}", std::process::id())?;
        Ok(Some(Self { _file: file }))
    }

    /// The pid the holder wrote, if the file has one.
    pub fn holder(path: &Path) -> Option<u32> {
        std::fs::read_to_string(path).ok()?.trim().parse().ok()
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::testing::TempDir;

    #[test]
    fn only_one_holder_at_a_time_and_dropping_releases() {
        let dir = TempDir::new();
        let path = dir.path().join("wayland-1.lock");
        let lock = InstanceLock::try_take(&path).unwrap();
        assert!(lock.is_some());
        assert!(InstanceLock::try_take(&path).unwrap().is_none());
        assert_eq!(InstanceLock::holder(&path), Some(std::process::id()));
        drop(lock);
        assert!(InstanceLock::try_take(&path).unwrap().is_some());
    }
}
