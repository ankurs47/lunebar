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
}
