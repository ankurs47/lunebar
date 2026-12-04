namespace Lunebar {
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
