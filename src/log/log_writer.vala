namespace Lunebar {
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
    [GIR (visible = false)]
    public class LogWriter {
        private LogFilter filter;
        private bool journal;

        internal LogWriter (LogFilter filter) {
            this.filter = filter;
            journal = GLib.Log.writer_is_journald (stderr.fileno ());
        }

        internal LogWriterOutput write (LogLevelFlags flags, GLib.LogField[] fields) {
            var entry = new LogEntry (fields);
            var level = LogLevel.from_flags (flags);
            if (!filter.shows (level, entry.domain)) return LogWriterOutput.HANDLED;
            if (journal && GLib.Log.writer_journald (flags, fields) == LogWriterOutput.HANDLED) {
                return LogWriterOutput.HANDLED;
            }
            stderr.puts (format_line (new DateTime.now_local (), level, Log.label (entry.domain), entry.file,
                                      entry.line, entry.message));
            return LogWriterOutput.HANDLED;
        }

        // A message as shown on a terminal: `10:42:07.381 W config  widgets/github.js:12: text`.
        public static string format_line (DateTime time, LogLevel level, string source, string? file, int line,
                                          string message) {
            var at = file != null ? "%s:%d: ".printf (file, line) : "";
            return "%s.%03d %s %-7s %s%s\n".printf (time.format ("%H:%M:%S"), time.get_microsecond () / 1000,
                                                    level.letter ().to_string (), source, at, message);
        }
    }
}
