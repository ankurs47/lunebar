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
            if (level == LogLevel.DEBUG && !LogDomain.is_lunebar (domain)) return debugged (domain);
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
}
