namespace Lunebar {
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
}
