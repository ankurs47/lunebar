// Becoming the display's one bar (ipc.md, "Single instance and restarts"): take the lock, or with
// `--replace` ask the running bar to quit and wait for its lock.
use std::time::{Duration, Instant};

use super::lock::InstanceLock;
use super::{Paths, Request, client};

/// How long `--replace` waits for the running bar to let go.
pub const REPLACE_WAIT: Duration = Duration::from_secs(5);

/// The instance lock, or why this process can't be the bar; blocks up to `wait` with `replace`.
pub fn claim(paths: &Paths, replace: bool, wait: Duration) -> Result<InstanceLock, String> {
    paths.create_dir().map_err(|e| format!("can't make the socket's folder: {e}"))?;
    let take = || {
        InstanceLock::try_take(&paths.lock).map_err(|e| format!("{}: {e}", paths.lock.display()))
    };
    if let Some(lock) = take()? {
        return Ok(lock);
    }
    if !replace {
        let pid =
            InstanceLock::holder(&paths.lock).map_or_else(String::new, |p| format!(" (pid {p})"));
        return Err(format!(
            "a bar is already running on this display{pid}; use --replace to replace it"
        ));
    }
    let quit = Request::new("quit", Vec::new());
    let deadline = Instant::now() + wait;
    let mut asked = false;
    loop {
        // A bar that took the lock but isn't listening yet is asked again; the lock decides.
        if !asked {
            let left = deadline.saturating_duration_since(Instant::now());
            let sent = client::send_within(&paths.socket, &quit, left);
            asked = !matches!(sent, Err(client::Failure::NoBar(_)));
        }
        if let Some(lock) = take()? {
            return Ok(lock);
        }
        if Instant::now() > deadline {
            return Err(format!("the running bar didn't quit within {} s", wait.as_secs()));
        }
        std::thread::sleep(Duration::from_millis(50));
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::testing::{TempDir, temp_dir};

    fn paths(dir: &TempDir) -> Paths {
        let socket = dir.path().join("run/bar.sock");
        Paths { lock: socket.with_extension("lock"), socket }
    }

    #[test]
    fn a_second_bar_is_refused_with_the_first_ones_pid() {
        let dir = temp_dir();
        let _first = claim(&paths(&dir), false, Duration::ZERO).unwrap();
        let err = claim(&paths(&dir), false, Duration::ZERO).unwrap_err();
        assert!(err.contains(&format!("pid {}", std::process::id())), "{err}");
    }

    #[test]
    fn replace_does_not_wait_on_a_silent_bar_past_its_deadline() {
        let dir = temp_dir();
        let paths = paths(&dir);
        let _first = claim(&paths, false, Duration::ZERO).unwrap();
        let _silent = std::os::unix::net::UnixListener::bind(&paths.socket).unwrap();
        let started = Instant::now();
        let err = claim(&paths, true, Duration::from_millis(200)).unwrap_err();
        assert!(err.contains("didn't quit"), "{err}");
        assert!(started.elapsed() < Duration::from_secs(3), "{:?}", started.elapsed());
    }

    #[test]
    fn replace_waits_for_the_lock() {
        let dir = temp_dir();
        let first = claim(&paths(&dir), false, Duration::ZERO).unwrap();
        assert!(
            claim(&paths(&dir), true, Duration::from_millis(100))
                .unwrap_err()
                .contains("didn't quit")
        );
        let releaser = std::thread::spawn(move || {
            std::thread::sleep(Duration::from_millis(100));
            drop(first);
        });
        assert!(claim(&paths(&dir), true, Duration::from_secs(5)).is_ok());
        releaser.join().unwrap();
    }
}
