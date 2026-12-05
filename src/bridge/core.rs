// Host functions about the runtime itself: what it runs in, logging, handles and files.
use std::io::Write as _;
use std::path::Path;
use std::rc::Weak;

use gtk::glib;

use super::{Bridge, add};
use crate::engine::{Host, HostError, Value};

pub(super) fn register(host: &Host, weak: &Weak<Bridge>) {
    add(host, weak, "info", |b, _| Ok(info(b)));
    add(host, weak, "exit", |b, args| {
        (b.options.on_exit)(i32::try_from(args.i64(0)?).unwrap_or(1));
        Ok(Value::Null)
    });
    add(host, weak, "free", |b, args| {
        b.handles.free(args.u32(0)?);
        Ok(Value::Null)
    });
    add(host, weak, "handle_counts", |b, _| {
        Ok(Value::object(b.handles.counts().into_iter().map(|(k, n)| (k, Value::from(n as i64)))))
    });
    add(host, weak, "track_module", |b, args| {
        let path = args.string(0)?;
        let mut tracked = b.tracked.borrow_mut();
        if !tracked.contains(&path) {
            tracked.push(path);
        }
        Ok(Value::Null)
    });
    host.add("log", |args| {
        let level = log_level(&args.string(0)?)?;
        let (source, widget, file) = (args.string(1)?, args.opt_string(2)?, args.opt_string(3)?);
        let line = u32::try_from(args.i64(4)?).unwrap_or(0);
        crate::log::console(
            level,
            &source,
            widget.as_deref(),
            file.as_deref(),
            line,
            &args.string(5)?,
        );
        Ok(Value::Null)
    });
    // For the test harness, whose output is TAP-like lines rather than log entries.
    host.add("print", |args| {
        let text = format!("{}\n", args.string(0)?);
        let _ = if args.bool(1).unwrap_or(false) {
            std::io::stderr().write_all(text.as_bytes())
        } else {
            std::io::stdout().write_all(text.as_bytes())
        };
        Ok(Value::Null)
    });
    host.add("file_exists", |args| Ok(Path::new(&args.string(0)?).exists().into()));
    // read_text(path): a small file's text, or null; for benchmarks reading /proc.
    host.add("read_text", |args| Ok(std::fs::read_to_string(args.string(0)?).ok().into()));
    host.add("monotonic_us", |_| Ok(glib::monotonic_time().into()));
    host.add("real_us", |_| Ok(glib::real_time().into()));
}

fn info(b: &Bridge) -> Value {
    let path = |p: &Path| Value::from(p.to_string_lossy().into_owned());
    Value::object([
        ("version", env!("CARGO_PKG_VERSION").into()),
        ("config_dir", path(&b.options.config_dir)),
        ("home_dir", path(&glib::home_dir())),
        ("hostname", glib::host_name().to_string().into()),
        ("test_file", b.options.test_file.as_deref().map_or(Value::Null, path)),
        ("display", (gtk::is_initialized() && gtk::gdk::Display::default().is_some()).into()),
    ])
}

fn log_level(name: &str) -> Result<log::Level, HostError> {
    Ok(match name {
        "debug" => log::Level::Debug,
        "info" => log::Level::Info,
        "warn" => log::Level::Warn,
        "error" => log::Level::Error,
        other => return Err(HostError::invalid(format!("log: no level '{other}'"))),
    })
}
