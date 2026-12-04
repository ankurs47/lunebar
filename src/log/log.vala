namespace Lunebar {
    // The one way Lunebar's messages reach the log, from Vala and from the JS console. Not
    // documented for config code: `console` is the API. A source is `core`, `config`, a backend or
    // a service's name; it logs under the GLib domain `Lunebar-<source>`, so other domains (`Gtk`,
    // `Gjs`) are libraries.
    public abstract class Log : Object {
        [GIR (visible = false)]
        public const string DOMAIN_PREFIX = "Lunebar-";

        [GIR (visible = false)]
        public static bool is_lunebar (string? domain) {
            return domain != null && domain.has_prefix (DOMAIN_PREFIX);
        }

        // What a line shows for a domain: the source for Lunebar's, the domain for a library's.
        [GIR (visible = false)]
        public static string label (string? domain) {
            if (domain == null) return "-";
            return is_lunebar (domain) ? domain.substring (DOMAIN_PREFIX.length) : domain;
        }

        // What the installed writer shows; null shows everything, as when nothing is installed.
        [GIR (visible = false)]
        public static LogFilter? filter;

        // Whether a message at `level` from `source` would be shown: a guard for arguments that
        // are costly to compute.
        public static bool enabled (LogLevel level, string source) {
            return filter == null || filter.shows_source (level, source);
        }

        private static LogSource? core_source;

        // Vala code logs through a LogSource: one held by each service or backend, and this one
        // for the core (`Log.core.warn (...)`). Made on first use, since a static field's
        // initializer would wait for the class to be instantiated, which an abstract one never is.
        [GIR (visible = false)]
        public static LogSource core {
            get {
                if (core_source == null) core_source = new LogSource ("core");
                return core_source;
            }
        }

        // A log bound to the source `name`, for its owner to hold so its calls don't repeat it.
        [GIR (visible = false)]
        public static LogSource source (string name) {
            return new LogSource (name);
        }

        // Formats a LogSource's message; [Diagnostics] put the call site at the start of `format`.
        internal static void write (LogLevel level, string source, string format, va_list args, Error? failure) {
            string? file;
            int line;
            var message = strip_call_site (format, out file, out line).vprintf (args);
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
            var domain = DOMAIN_PREFIX + source;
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

        // The format without the `file:line: ` prefix valac's [Diagnostics] added, and the file and
        // line it named; a format with no prefix comes back whole, with no file.
        [GIR (visible = false)]
        public static string strip_call_site (string format, out string? file, out int line) {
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

        private static GLib.LogField field (string key, string value) {
            GLib.LogField f = { key, value, -1 };
            return f;
        }
    }
}
