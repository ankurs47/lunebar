// Where the socket and the lock are: `$XDG_RUNTIME_DIR/lunebar/<display>.sock` and `.lock` beside
// it, or `LUNEBAR_SOCKET` (ipc.md, "Socket and protocol").
use std::path::{Path, PathBuf};

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Paths {
    pub socket: PathBuf,
    pub lock: PathBuf,
}

impl Paths {
    /// The paths for the environment `var` reads; the error says what's missing.
    pub fn resolve(var: impl Fn(&str) -> Option<String>) -> Result<Self, String> {
        let socket = match var("LUNEBAR_SOCKET").filter(|s| !s.is_empty()) {
            Some(socket) => PathBuf::from(socket),
            None => default_socket(&var)?,
        };
        Ok(Self { lock: socket.with_extension("lock"), socket })
    }

    /// The folder both live in, made 0700 if it's missing.
    pub fn create_dir(&self) -> std::io::Result<()> {
        use std::os::unix::fs::DirBuilderExt;
        match self.socket.parent().filter(|p| !p.as_os_str().is_empty()) {
            Some(dir) => std::fs::DirBuilder::new().recursive(true).mode(0o700).create(dir),
            None => Ok(()),
        }
    }
}

fn default_socket(var: &impl Fn(&str) -> Option<String>) -> Result<PathBuf, String> {
    let runtime = var("XDG_RUNTIME_DIR")
        .filter(|s| !s.is_empty())
        .ok_or("XDG_RUNTIME_DIR is not set (or set LUNEBAR_SOCKET)")?;
    let display = var("WAYLAND_DISPLAY")
        .filter(|s| !s.is_empty())
        .ok_or("WAYLAND_DISPLAY is not set (or set LUNEBAR_SOCKET)")?;
    // WAYLAND_DISPLAY may be a path to the compositor's socket.
    let name = Path::new(&display)
        .file_name()
        .map_or(display.clone(), |n| n.to_string_lossy().into_owned());
    Ok(Path::new(&runtime).join("lunebar").join(format!("{name}.sock")))
}

#[cfg(test)]
mod tests {
    use super::*;

    fn env<'a>(pairs: &'a [(&'a str, &'a str)]) -> impl Fn(&str) -> Option<String> + 'a {
        |name| pairs.iter().find(|(k, _)| *k == name).map(|(_, v)| (*v).to_owned())
    }

    #[test]
    fn the_socket_is_named_after_the_display() {
        let paths = Paths::resolve(env(&[
            ("XDG_RUNTIME_DIR", "/run/user/1"),
            ("WAYLAND_DISPLAY", "wayland-1"),
        ]));
        assert_eq!(
            paths,
            Ok(Paths {
                socket: "/run/user/1/lunebar/wayland-1.sock".into(),
                lock: "/run/user/1/lunebar/wayland-1.lock".into(),
            })
        );
    }

    #[test]
    fn a_display_given_as_a_path_uses_its_base_name() {
        let paths = Paths::resolve(env(&[
            ("XDG_RUNTIME_DIR", "/run/user/1"),
            ("WAYLAND_DISPLAY", "/tmp/nested/wayland-9"),
        ]));
        assert_eq!(paths.map(|p| p.socket), Ok("/run/user/1/lunebar/wayland-9.sock".into()));
    }

    #[test]
    fn lunebar_socket_overrides_and_needs_nothing_else() {
        let paths = Paths::resolve(env(&[("LUNEBAR_SOCKET", "/tmp/x/bar.sock")]));
        assert_eq!(
            paths,
            Ok(Paths { socket: "/tmp/x/bar.sock".into(), lock: "/tmp/x/bar.lock".into() })
        );
    }

    #[test]
    fn a_missing_display_is_an_error() {
        let paths = Paths::resolve(env(&[("XDG_RUNTIME_DIR", "/run/user/1")]));
        assert!(paths.unwrap_err().contains("WAYLAND_DISPLAY"));
    }
}
