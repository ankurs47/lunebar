// GLib's writer for the process: structured entries to journald when stderr is the journal, else
// short lines on stderr.
use std::io::Write as _;

use gtk::glib;
use log::Level;

use super::{DOMAIN_PREFIX, filter};

pub fn install() {
    let journal = glib::log_writer_is_journald(std::io::stderr());
    glib::log_set_writer_func(move |level, fields| write(journal, level, fields));
}

fn write(
    journal: bool,
    level: glib::LogLevel,
    fields: &[glib::LogField<'_>],
) -> glib::LogWriterOutput {
    let field = |key: &str| fields.iter().find(|f| f.key() == key).and_then(|f| f.value_str());
    let domain = field("GLIB_DOMAIN");
    let level_ours = match level {
        glib::LogLevel::Error | glib::LogLevel::Critical => Level::Error,
        glib::LogLevel::Warning => Level::Warn,
        glib::LogLevel::Message | glib::LogLevel::Info => Level::Info,
        glib::LogLevel::Debug => Level::Debug,
    };
    if !filter().shows(level_ours, domain) {
        return glib::LogWriterOutput::Handled;
    }
    if journal && glib::log_writer_journald(level, fields) == glib::LogWriterOutput::Handled {
        return glib::LogWriterOutput::Handled;
    }
    let source = domain.map_or("-", |d| d.strip_prefix(DOMAIN_PREFIX).unwrap_or(d));
    let line = field("CODE_LINE").and_then(|l| l.parse().ok()).unwrap_or(0);
    let now = glib::DateTime::now_local().ok();
    let text = format_line(
        now.as_ref(),
        level_ours,
        source,
        field("CODE_FILE"),
        line,
        field("MESSAGE").unwrap_or(""),
    );
    // Nothing better to do if stderr is gone.
    let _ = std::io::stderr().write_all(text.as_bytes());
    glib::LogWriterOutput::Handled
}

/// A message as shown on a terminal: `10:42:07.381 W config  widgets/github.js:12: text`.
pub fn format_line(
    time: Option<&glib::DateTime>,
    level: Level,
    source: &str,
    file: Option<&str>,
    line: u32,
    message: &str,
) -> String {
    let at = file.map(|f| format!("{f}:{line}: ")).unwrap_or_default();
    let clock = time.map(|t| {
        format!("{}.{:03} ", t.format("%H:%M:%S").unwrap_or_default(), t.microsecond() / 1000)
    });
    let letter = match level {
        Level::Error => 'E',
        Level::Warn => 'W',
        Level::Info => 'I',
        Level::Debug | Level::Trace => 'D',
    };
    format!("{}{letter} {source:<7} {at}{message}\n", clock.unwrap_or_default())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn lines_show_time_level_source_and_site() {
        let time = glib::DateTime::from_local(2026, 1, 2, 10, 42, 7.381).unwrap();
        let line = format_line(
            Some(&time),
            Level::Warn,
            "config",
            Some("widgets/github.js"),
            12,
            "rate limited",
        );
        assert_eq!(line, "10:42:07.381 W config  widgets/github.js:12: rate limited\n");
        assert_eq!(format_line(None, Level::Info, "core", None, 0, "hi"), "I core    hi\n");
    }
}
