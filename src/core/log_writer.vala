namespace Lunebar {
    // Which messages are shown: all at `threshold` or above, except libraries' debug messages,
    // shown only for the domains named in G_MESSAGES_DEBUG (diagnostics.md, "The log").
    [GIR (visible = false)]
    public class LogFilter {
        public LogLevel threshold;
        private string[] debug_domains;

        public LogFilter (LogLevel threshold, string? messages_debug) {
            this.threshold = threshold;
            debug_domains = (messages_debug ?? "").split_set (", ");
        }

        public bool shows (LogLevel level, string? domain) {
            if (level == LogLevel.DEBUG && !LogSource.is_lunebar (domain)) return debugged (domain);
            return level >= threshold;
        }

        // `shows` for one of Lunebar's sources, without building its domain: called on every log
        // call, before the message is formatted. Per-source levels come with --log-level (#32).
        public bool shows_source (LogLevel level, string source) {
            return level >= threshold;
        }

        private bool debugged (string? domain) {
            return "all" in debug_domains || (domain != null && domain in debug_domains);
        }
    }

    // A message as shown on a terminal: `10:42:07.381 W config  widgets/github.js:12: text`.
    [GIR (visible = false)]
    [Compact]
    public class LogLine {
        public static string format (DateTime time, LogLevel level, string source, string? file, int line,
                                     string message) {
            var at = file != null ? "%s:%d: ".printf (file, line) : "";
            return "%s.%03d %s %-7s %s%s\n".printf (time.format ("%H:%M:%S"), time.get_microsecond () / 1000,
                                                    level.letter ().to_string (), source, at, message);
        }
    }

    // The fields of a structured message that a line shows.
    internal class LogEntry {
        public string? domain;
        public string message = "";
        public string? file;
        public int line;

        public LogEntry (GLib.LogField[] fields) {
            foreach (unowned var f in fields) {
                if (f.key == "GLIB_DOMAIN") domain = text_of (f);
                else if (f.key == "MESSAGE") message = text_of (f);
                else if (f.key == "CODE_FILE") file = text_of (f);
                else if (f.key == "CODE_LINE") line = int.parse (text_of (f));
            }
        }

        private static string text_of (GLib.LogField f) {
            unowned string text = (string) f.value;
            // substring reads at most `length` bytes, so an unterminated value is safe.
            return f.length < 0 ? text : text.substring (0, (long) f.length);
        }
    }

    // GLib's writer for the process: structured entries to journald when stderr is the journal,
    // else short lines on stderr.
    internal class LogWriter {
        private LogFilter filter;
        private bool journal;

        public LogWriter (LogFilter filter) {
            this.filter = filter;
            journal = GLib.Log.writer_is_journald (stderr.fileno ());
        }

        public LogWriterOutput write (LogLevelFlags flags, GLib.LogField[] fields) {
            var entry = new LogEntry (fields);
            var level = LogLevel.from_flags (flags);
            if (!filter.shows (level, entry.domain)) return LogWriterOutput.HANDLED;
            if (journal && GLib.Log.writer_journald (flags, fields) == LogWriterOutput.HANDLED) {
                return LogWriterOutput.HANDLED;
            }
            stderr.puts (LogLine.format (new DateTime.now_local (), level, LogSource.of_domain (entry.domain),
                                         entry.file, entry.line, entry.message));
            return LogWriterOutput.HANDLED;
        }
    }
}
