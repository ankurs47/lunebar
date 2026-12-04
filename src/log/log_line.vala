namespace Lunebar {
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
}
