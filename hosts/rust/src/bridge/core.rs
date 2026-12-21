// Host functions about the runtime itself: what it runs in, logging, handles and files.
use std::io::Write as _;
use std::path::Path;
use std::rc::{Rc, Weak};

use gtk::glib;

use super::Bridge;
use super::bindings::core as host_core;
use crate::engine::Host;
use crate::platform::env::USER_GTK_THEME;
use crate::platform::log as platform_log;
use crate::value::{HostError, Value};

pub(super) fn register(host: &Host, weak: &Weak<Bridge>) {
    host_core::register(host, weak, Rc::new(Handlers));
}

struct Handlers;

impl host_core::Handlers for Handlers {
    fn info(&self, b: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(info(b))
    }

    fn exit(&self, b: &Rc<Bridge>, code: i64) -> Result<Value, HostError> {
        (b.options.on_exit)(i32::try_from(code).unwrap_or(1));
        Ok(Value::Null)
    }

    fn free(&self, b: &Rc<Bridge>, handle: u32) -> Result<Value, HostError> {
        b.handles.free(handle);
        Ok(Value::Null)
    }

    fn handle_counts(&self, b: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(Value::object(b.handles.counts().into_iter().map(|(k, n)| (k, Value::from(n as i64)))))
    }

    fn track_module(&self, b: &Rc<Bridge>, path: String) -> Result<Value, HostError> {
        let mut tracked = b.tracked.borrow_mut();
        if !tracked.contains(&path) {
            tracked.push(path);
        }
        Ok(Value::Null)
    }

    fn log(
        &self,
        _: &Rc<Bridge>,
        level: String,
        source: String,
        widget: Option<String>,
        file: Option<String>,
        line: i64,
        message: String,
    ) -> Result<Value, HostError> {
        let level = platform_log::level_named(&level)
            .ok_or_else(|| HostError::invalid(format!("no level '{level}'")))?;
        let line = u32::try_from(line).unwrap_or(0);
        platform_log::console(level, &source, widget.as_deref(), file.as_deref(), line, &message);
        Ok(Value::Null)
    }

    fn print(
        &self,
        _: &Rc<Bridge>,
        text: String,
        stderr: Option<bool>,
    ) -> Result<Value, HostError> {
        let text = format!("{text}\n");
        let _ = if stderr.unwrap_or(false) {
            std::io::stderr().write_all(text.as_bytes())
        } else {
            std::io::stdout().write_all(text.as_bytes())
        };
        Ok(Value::Null)
    }

    fn file_exists(&self, _: &Rc<Bridge>, path: String) -> Result<Value, HostError> {
        Ok(Path::new(&path).exists().into())
    }

    fn monotonic_us(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(glib::monotonic_time().into())
    }

    fn real_us(&self, _: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(glib::real_time().into())
    }
}

fn info(b: &Bridge) -> Value {
    let path = |p: &Path| Value::from(p.to_string_lossy().into_owned());
    Value::object([
        ("version", env!("LUNEBAR_VERSION").into()),
        ("config_dir", path(&b.options.config_dir)),
        ("home_dir", path(&glib::home_dir())),
        ("hostname", glib::host_name().to_string().into()),
        (
            "env",
            environment(
                std::env::vars_os()
                    .filter_map(|(k, v)| Some((k.into_string().ok()?, v.into_string().ok()?))),
                USER_GTK_THEME.get().map(String::as_str),
            ),
        ),
        ("test_file", b.options.test_file.as_deref().map_or(Value::Null, path)),
        ("display", (gtk::is_initialized() && gtk::gdk::Display::default().is_some()).into()),
    ])
}

// The environment as the user started the bar with it: `GTK_THEME` was taken out of the process's
// own (main.rs), so it is put back. Names or values that aren't UTF-8 are skipped.
fn environment(
    vars: impl IntoIterator<Item = (String, String)>,
    user_gtk_theme: Option<&str>,
) -> Value {
    let theme = user_gtk_theme.map(|t| ("GTK_THEME".to_owned(), t.to_owned()));
    Value::object(vars.into_iter().chain(theme).map(|(k, v)| (k, Value::from(v))))
}

#[cfg(test)]
mod tests {
    use super::*;

    fn pair(k: &str, v: &str) -> (String, String) {
        (k.to_owned(), v.to_owned())
    }

    #[test]
    fn environment_restores_the_users_gtk_theme() {
        let value = environment([pair("HOME", "/home/a")], Some("Adwaita:dark"));
        let Value::Object(fields) = value else { panic!("not an object") };
        let get = |name: &str| fields.iter().find(|(k, _)| k == name).map(|(_, v)| v.clone());
        assert_eq!(get("HOME"), Some(Value::from("/home/a".to_owned())));
        assert_eq!(get("GTK_THEME"), Some(Value::from("Adwaita:dark".to_owned())));
    }

    #[test]
    fn environment_without_a_user_theme_has_none() {
        let Value::Object(fields) = environment([pair("A", "1")], None) else {
            panic!("not an object")
        };
        assert_eq!(fields.len(), 1);
    }
}
