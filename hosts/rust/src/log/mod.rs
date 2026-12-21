// The log (diagnostics.md, "The log"). Rust code uses the `log` crate's macros; a service passes
// its name as the target (`log::warn!(target: "network", "gone")`), and anything else logs as
// `core`. JS's `console` reaches `console()`. Both go through GLib's structured logging, so GTK's
// messages and Lunebar's share one writer: journald entries, or short lines on stderr.
mod filter;
mod writer;

use std::cell::RefCell;
use std::rc::Rc;
use std::sync::{LazyLock, RwLock};

use gtk::glib;
use log::Level;

pub use filter::Filter;
pub use writer::format_line;

/// The GLib domain of Lunebar's messages is this plus the source: `Lunebar-network`.
pub const DOMAIN_PREFIX: &str = "Lunebar-";

static FILTER: LazyLock<RwLock<Filter>> =
    LazyLock::new(|| RwLock::new(Filter::new(Level::Info, None)));

/// Sends the `log` macros and GLib's own messages through `filter`; once per process.
pub fn install(filter: Filter) {
    set_filter(filter);
    // Fails only if a logger is already set, which leaves that one in place.
    let _ = log::set_logger(&GlibLogger);
    log::set_max_level(log::LevelFilter::Trace);
    writer::install();
}

/// What is shown from now on (`lunebar msg log`).
pub fn set_filter(filter: Filter) {
    *FILTER.write().unwrap_or_else(|e| e.into_inner()) = filter;
}

fn filter() -> std::sync::RwLockReadGuard<'static, Filter> {
    FILTER.read().unwrap_or_else(|e| e.into_inner())
}

/// One message as Lunebar logs it.
#[derive(Clone, Debug, PartialEq)]
pub struct Record {
    pub level: Level,
    pub source: String,
    pub widget: Option<String>,
    pub file: Option<String>,
    pub line: u32,
    pub message: String,
}

/// For the JS `console`, which knows the widget and the calling frame's file and line.
pub fn console(
    level: Level,
    source: &str,
    widget: Option<&str>,
    file: Option<&str>,
    line: u32,
    message: &str,
) {
    if filter().shows_source(level, source) {
        emit(Record {
            level,
            source: source.to_owned(),
            widget: widget.map(str::to_owned),
            file: file.map(str::to_owned),
            line,
            message: message.to_owned(),
        });
    }
}

// The `log` crate's logger: the target is the source, unless it's a module path (`lunebar::...`).
struct GlibLogger;

impl log::Log for GlibLogger {
    fn enabled(&self, metadata: &log::Metadata<'_>) -> bool {
        filter().shows_source(metadata.level(), source_of(metadata.target()))
    }

    fn log(&self, record: &log::Record<'_>) {
        if self.enabled(record.metadata()) {
            emit(Record {
                level: record.level(),
                source: source_of(record.target()).to_owned(),
                widget: None,
                file: record.file().map(str::to_owned),
                line: record.line().unwrap_or(0),
                message: record.args().to_string(),
            });
        }
    }

    fn flush(&self) {}
}

fn source_of(target: &str) -> &str {
    if target.starts_with("lunebar") { "core" } else { target }
}

thread_local! {
    static CAPTURE: RefCell<Option<Rc<RefCell<Vec<Record>>>>> = const { RefCell::new(None) };
}

/// Records this thread's messages in place of the writer while the guard lives; for tests. The
/// `log` macros reach it once a test has called `capture`, which installs the logger.
pub fn capture() -> Capture {
    let _ = log::set_logger(&GlibLogger);
    log::set_max_level(log::LevelFilter::Trace);
    let records = Rc::new(RefCell::new(Vec::new()));
    CAPTURE.with(|c| *c.borrow_mut() = Some(records.clone()));
    Capture { records }
}

pub struct Capture {
    records: Rc<RefCell<Vec<Record>>>,
}

impl Capture {
    pub fn records(&self) -> Vec<Record> {
        self.records.borrow().clone()
    }

    pub fn messages(&self) -> Vec<String> {
        self.records.borrow().iter().map(|r| r.message.clone()).collect()
    }
}

impl Drop for Capture {
    fn drop(&mut self) {
        CAPTURE.with(|c| c.borrow_mut().take());
    }
}

// GLib's level for ours; `error` is CRITICAL, since GLib's ERROR aborts.
fn glib_level(level: Level) -> glib::LogLevel {
    match level {
        Level::Error => glib::LogLevel::Critical,
        Level::Warn => glib::LogLevel::Warning,
        Level::Info => glib::LogLevel::Info,
        Level::Debug | Level::Trace => glib::LogLevel::Debug,
    }
}

// Ours for GLib's: its MESSAGE counts as `info`.
fn level_of_glib(level: glib::LogLevel) -> Level {
    match level {
        glib::LogLevel::Error | glib::LogLevel::Critical => Level::Error,
        glib::LogLevel::Warning => Level::Warn,
        glib::LogLevel::Message | glib::LogLevel::Info => Level::Info,
        glib::LogLevel::Debug => Level::Debug,
    }
}

/// A level by the name config code and the JS `console` use: `debug`, `info`, `warn`, `error`.
pub fn level_named(name: &str) -> Option<Level> {
    Some(match name {
        "debug" => Level::Debug,
        "info" => Level::Info,
        "warn" => Level::Warn,
        "error" => Level::Error,
        _ => return None,
    })
}

// Logs with the source as the GLib domain, so the writer filters and shows it like any message.
fn emit(record: Record) {
    if let Some(records) = CAPTURE.with(|c| c.borrow().clone()) {
        records.borrow_mut().push(record);
        return;
    }
    let domain = format!("{DOMAIN_PREFIX}{}", record.source);
    let line = record.line.to_string();
    let mut fields = vec![
        glib::LogField::new(glib::gstr!("MESSAGE"), record.message.as_bytes()),
        glib::LogField::new(glib::gstr!("GLIB_DOMAIN"), domain.as_bytes()),
        glib::LogField::new(glib::gstr!("LUNEBAR_SOURCE"), record.source.as_bytes()),
    ];
    if let Some(widget) = &record.widget {
        fields.push(glib::LogField::new(glib::gstr!("LUNEBAR_WIDGET"), widget.as_bytes()));
    }
    if let Some(file) = &record.file {
        fields.push(glib::LogField::new(glib::gstr!("CODE_FILE"), file.as_bytes()));
        fields.push(glib::LogField::new(glib::gstr!("CODE_LINE"), line.as_bytes()));
    }
    glib::log_structured_array(glib_level(record.level), &fields);
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn targets_are_sources_and_module_paths_are_core() {
        let capture = capture();
        log::warn!(target: "network", "gone after {} s", 3);
        let line = line!() + 1;
        log::warn!("can't connect: {}", std::io::Error::other("refused"));
        let records = capture.records();
        assert_eq!(
            (records[0].source.as_str(), records[0].message.as_str()),
            ("network", "gone after 3 s")
        );
        assert_eq!((records[1].source.as_str(), records[1].line), ("core", line));
        assert!(records[1].file.as_deref().unwrap().ends_with("log/mod.rs"));
    }

    #[test]
    fn debug_is_hidden_at_the_default_level() {
        let capture = capture();
        log::debug!("hidden");
        console(Level::Debug, "config", None, None, 0, "hidden too");
        assert!(capture.records().is_empty());
    }
}
