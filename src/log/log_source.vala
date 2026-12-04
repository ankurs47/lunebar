namespace Lunebar {
    // A log bound to one source (a service's or a backend's name, or `core`), made by `Log.source`
    // and held by its owner: `log.warn ("gone")`, `log.failed (e, "can't connect")`. Messages are
    // formatted only when shown, and carry the call site's file and line.
    [GIR (visible = false)]
    [Compact (opaque = true)]
    public class LogSource {
        private string name;

        internal LogSource (string name) {
            this.name = name;
        }

        // Whether a message at `level` would be shown: a guard for costly arguments.
        public bool enabled (LogLevel level) {
            return Log.enabled (level, name);
        }

        [Diagnostics]
        [PrintfFormat]
        public void debug (string format, ...) {
            if (enabled (LogLevel.DEBUG)) Log.write (LogLevel.DEBUG, name, format, va_list (), null);
        }

        [Diagnostics]
        [PrintfFormat]
        public void info (string format, ...) {
            if (enabled (LogLevel.INFO)) Log.write (LogLevel.INFO, name, format, va_list (), null);
        }

        [Diagnostics]
        [PrintfFormat]
        public void warn (string format, ...) {
            if (enabled (LogLevel.WARN)) Log.write (LogLevel.WARN, name, format, va_list (), null);
        }

        [Diagnostics]
        [PrintfFormat]
        public void error (string format, ...) {
            if (enabled (LogLevel.ERROR)) Log.write (LogLevel.ERROR, name, format, va_list (), null);
        }

        // A caught `GLib.Error`, an operational failure, so logged at `warn` (diagnostics.md): the
        // message ends with the error's, and its domain and code are logged as fields of their own.
        // At another level, put `e.message` in the format instead.
        [Diagnostics]
        [PrintfFormat]
        public void failed (Error failure, string format, ...) {
            if (enabled (LogLevel.WARN)) Log.write (LogLevel.WARN, name, format, va_list (), failure);
        }
    }
}
