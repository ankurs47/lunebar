namespace Lunebar {
    // A log bound to one source (a service's or a backend's name, or `core`), made by `Log.source`
    // and held by its owner: `log.warn ("gone")`, `log.with (e).warn ("can't connect")`. Messages
    // are formatted only when shown, and carry the call site's file and line.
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

        public LogSourceWith @with (Error failure) {
            return new LogSourceWith (name, failure);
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
    }

    // A caught error waiting for its level: the message ends with the error's, and its domain and
    // code are logged as fields of their own.
    [GIR (visible = false)]
    [Compact (opaque = true)]
    public class LogSourceWith {
        private string name;
        // Used at once, while the caller still holds the error, so it isn't copied.
        private unowned Error failure;

        internal LogSourceWith (string name, Error failure) {
            this.name = name;
            this.failure = failure;
        }

        [Diagnostics]
        [PrintfFormat]
        public void debug (string format, ...) {
            if (Log.enabled (LogLevel.DEBUG, name)) Log.write (LogLevel.DEBUG, name, format, va_list (), failure);
        }

        [Diagnostics]
        [PrintfFormat]
        public void info (string format, ...) {
            if (Log.enabled (LogLevel.INFO, name)) Log.write (LogLevel.INFO, name, format, va_list (), failure);
        }

        [Diagnostics]
        [PrintfFormat]
        public void warn (string format, ...) {
            if (Log.enabled (LogLevel.WARN, name)) Log.write (LogLevel.WARN, name, format, va_list (), failure);
        }

        [Diagnostics]
        [PrintfFormat]
        public void error (string format, ...) {
            if (Log.enabled (LogLevel.ERROR, name)) Log.write (LogLevel.ERROR, name, format, va_list (), failure);
        }
    }
}
