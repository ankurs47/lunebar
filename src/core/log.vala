namespace Lunebar {
    // Lunebar's log levels (diagnostics.md, "The log").
    public enum LogLevel {
        DEBUG,
        INFO,
        WARN,
        ERROR;

        // GLib's flag for the level; `error` is CRITICAL, since GLib's ERROR aborts.
        [GIR (visible = false)]
        public LogLevelFlags to_flags () {
            switch (this) {
                case DEBUG: return LogLevelFlags.LEVEL_DEBUG;
                case INFO: return LogLevelFlags.LEVEL_INFO;
                case WARN: return LogLevelFlags.LEVEL_WARNING;
                default: return LogLevelFlags.LEVEL_CRITICAL;
            }
        }

        // GLib's MESSAGE counts as `info`.
        [GIR (visible = false)]
        public static LogLevel from_flags (LogLevelFlags flags) {
            if ((flags & (LogLevelFlags.LEVEL_ERROR | LogLevelFlags.LEVEL_CRITICAL)) != 0) return ERROR;
            if ((flags & LogLevelFlags.LEVEL_WARNING) != 0) return WARN;
            if ((flags & LogLevelFlags.LEVEL_DEBUG) != 0) return DEBUG;
            return INFO;
        }

        internal unichar letter () {
            return "DIWE"[this];
        }
    }

    // The one way Lunebar's messages reach the log, from Vala and from the JS console. Not
    // documented for config code: `console` is the API. A source is `core`, `config`, a backend or
    // a service's name.
    public abstract class Log : Object {
        // What the installed writer shows; null shows everything, as when nothing is installed.
        [GIR (visible = false)]
        public static LogFilter? filter;

        // Whether a message at `level` from `source` would be shown: a guard for arguments that
        // are costly to compute.
        public static bool enabled (LogLevel level, string source) {
            return filter == null || filter.shows_source (level, source);
        }

        // The level functions for Vala format the message only when it will be shown. With
        // [Diagnostics], valac prefixes the format with the call site (`bars.vala:91: `), which
        // `write` turns back into the file and line.
        [GIR (visible = false)]
        [Diagnostics]
        [PrintfFormat]
        public static void debug (string source, string format, ...) {
            if (enabled (LogLevel.DEBUG, source)) write (LogLevel.DEBUG, source, format, va_list (), null);
        }

        [GIR (visible = false)]
        [Diagnostics]
        [PrintfFormat]
        public static void info (string source, string format, ...) {
            if (enabled (LogLevel.INFO, source)) write (LogLevel.INFO, source, format, va_list (), null);
        }

        [GIR (visible = false)]
        [Diagnostics]
        [PrintfFormat]
        public static void warn (string source, string format, ...) {
            if (enabled (LogLevel.WARN, source)) write (LogLevel.WARN, source, format, va_list (), null);
        }

        [GIR (visible = false)]
        [Diagnostics]
        [PrintfFormat]
        public static void error (string source, string format, ...) {
            if (enabled (LogLevel.ERROR, source)) write (LogLevel.ERROR, source, format, va_list (), null);
        }

        // The level functions again, for a caught `GLib.Error`: `Log.with (e).warn (...)`.
        [GIR (visible = false)]
        public static LogWith @with (Error failure) {
            return new LogWith (failure);
        }

        // A log bound to one source, held by a service or backend so its calls don't repeat it.
        [GIR (visible = false)]
        public static LogSource source (string name) {
            return new LogSource (name);
        }

        internal static void write (LogLevel level, string source, string format, va_list args, Error? failure) {
            string? file;
            int line;
            var message = CallSite.strip (format, out file, out line).vprintf (args);
            if (failure != null) message += ": " + failure.message;
            emit (level, source, null, file, line, message, failure);
        }

        // For the JS `console`, which knows the widget's `name` and the calling frame's file and
        // line; GLib would only see the console's own code.
        public static void console (LogLevel level, string source, string? widget, string? file, int line,
                                    string message) {
            emit (level, source, widget, file, line, message, null);
        }

        // Logs with the source as the GLib domain, so the writer filters and shows it like any other
        // message; a failure's domain and code become fields of their own.
        private static void emit (LogLevel level, string source, string? widget, string? file, int line,
                                  string message, Error? failure) {
            var domain = LogDomain.for_source (source);
            var line_text = line.to_string ();
            var error_domain = failure != null ? failure.domain.to_string () : "";
            var error_code = failure != null ? failure.code.to_string () : "";
            GLib.LogField[] fields = {
                field ("MESSAGE", message),
                field ("GLIB_DOMAIN", domain),
                field ("LUNEBAR_SOURCE", source),
            };
            if (widget != null) fields += field ("LUNEBAR_WIDGET", widget);
            if (file != null) {
                fields += field ("CODE_FILE", file);
                fields += field ("CODE_LINE", line_text);
            }
            if (failure != null) {
                fields += field ("LUNEBAR_ERROR_DOMAIN", error_domain);
                fields += field ("LUNEBAR_ERROR_CODE", error_code);
            }
            GLib.log_structured_array (level.to_flags (), fields);
        }

        // Routes every GLib message (Lunebar's, GTK's, GJS's) through `filter`; once per process.
        [GIR (visible = false)]
        public static void install (LogFilter filter) {
            Log.filter = filter;
            var writer = new LogWriter (filter);
            GLib.Log.set_writer_func ((flags, fields) => writer.write (flags, fields));
        }

        private static GLib.LogField field (string key, string value) {
            GLib.LogField f = { key, value, -1 };
            return f;
        }
    }

    // A caught error waiting for its level: the message ends with the error's, and its domain
    // and code are logged as fields of their own.
    [GIR (visible = false)]
    [Compact (opaque = true)]
    public class LogWith {
        // Used at once, while the caller still holds the error, so it isn't copied.
        private unowned Error failure;

        internal LogWith (Error failure) {
            this.failure = failure;
        }

        [Diagnostics]
        [PrintfFormat]
        public void debug (string source, string format, ...) {
            if (Log.enabled (LogLevel.DEBUG, source)) Log.write (LogLevel.DEBUG, source, format, va_list (), failure);
        }

        [Diagnostics]
        [PrintfFormat]
        public void info (string source, string format, ...) {
            if (Log.enabled (LogLevel.INFO, source)) Log.write (LogLevel.INFO, source, format, va_list (), failure);
        }

        [Diagnostics]
        [PrintfFormat]
        public void warn (string source, string format, ...) {
            if (Log.enabled (LogLevel.WARN, source)) Log.write (LogLevel.WARN, source, format, va_list (), failure);
        }

        [Diagnostics]
        [PrintfFormat]
        public void error (string source, string format, ...) {
            if (Log.enabled (LogLevel.ERROR, source)) Log.write (LogLevel.ERROR, source, format, va_list (), failure);
        }
    }

    // Lunebar's sources are GLib domains under `Lunebar`: `Lunebar` is `core`, `Lunebar-network`
    // is `network`. Other domains (`Gtk`, `Gjs`) are libraries.
    [GIR (visible = false)]
    [Compact]
    public class LogDomain {
        public static string for_source (string source) {
            return source == "core" ? "Lunebar" : "Lunebar-" + source;
        }

        public static bool is_lunebar (string? domain) {
            return domain != null && (domain == "Lunebar" || domain.has_prefix ("Lunebar-"));
        }

        // The name shown on a line: the source for Lunebar's domains, the domain for libraries.
        public static string label (string? domain) {
            if (domain == null) return "-";
            if (domain == "Lunebar") return "core";
            return is_lunebar (domain) ? domain.substring ("Lunebar-".length) : domain;
        }
    }

    // The `file:line: ` prefix valac adds to a [Diagnostics] function's format string.
    [GIR (visible = false)]
    [Compact]
    public class CallSite {
        // The format without its prefix, and the file and line it named; a format with no prefix
        // comes back whole, with no file.
        public static string strip (string format, out string? file, out int line) {
            file = null;
            line = 0;
            var end = format.index_of (": ");
            if (end < 0) return format;
            var site = format.substring (0, end);
            var colon = site.last_index_of_char (':');
            if (colon < 0 || !int.try_parse (site.substring (colon + 1), out line)) return format;
            file = site.substring (0, colon);
            return format.substring (end + 2);
        }
    }
}
