namespace Lunebar {
    // The fields a bar's `output` matches on. Unknown fields are empty strings, so a match against
    // them fails.
    public class Output : Object {
        public Gdk.Monitor? monitor { get; construct; }
        public string connector { get; construct; default = ""; }
        public string make { get; construct; default = ""; }
        public string model { get; construct; default = ""; }
        public string description { get; construct; default = ""; }

        public Output (string connector, string make = "", string model = "", string description = "") {
            Object (connector: connector, make: make, model: model, description: description);
        }

        public Output.for_monitor (Gdk.Monitor monitor) {
            Object (
                monitor: monitor,
                connector: monitor.connector ?? "",
                make: monitor.manufacturer ?? "",
                model: monitor.model ?? "",
                description: monitor.description ?? ""
            );
        }

        // "DP-3 (Dell Inc. DELL U2723QE)", for logs and messages.
        public string to_string () {
            var name = string.joinv (" ", { make, model }).strip ();
            return name == "" ? connector : @"$connector ($name)";
        }
    }

    public enum OutputField {
        CONNECTOR,
        MAKE,
        MODEL,
        DESCRIPTION;

        public static OutputField parse (string name) throws ConfigError {
            switch (name) {
                case "connector": return CONNECTOR;
                case "make": return MAKE;
                case "model": return MODEL;
                case "description": return DESCRIPTION;
                default:
                    throw new ConfigError.INVALID (
                        "{ %s } is not a match field (connector, make, model, description)", name
                    );
            }
        }

        public unowned string value_of (Output output) {
            switch (this) {
                case CONNECTOR: return output.connector;
                case MAKE: return output.make;
                case MODEL: return output.model;
                default: return output.description;
            }
        }
    }

    public delegate bool OutputPredicate (Output output);

    // Which outputs get a bar (config.md, "Matching outputs"). The JS layer builds these from the
    // config's `output` value; RegExps become GLib regexes and functions a predicate.
    public abstract class OutputMatch : Object {
        public abstract bool matches (Output output);

        public static OutputMatch all () {
            return new GlobMatch ("*");
        }
    }

    // A connector name with `*` as a wildcard: 'DP-1', 'DP-*', '*'.
    public class GlobMatch : OutputMatch {
        public string glob { get; construct; }

        private PatternSpec pattern;

        public GlobMatch (string glob) {
            Object (glob: glob);
        }

        construct {
            pattern = new PatternSpec (glob);
        }

        public override bool matches (Output output) {
            return pattern.match_string (output.connector);
        }
    }

    // { make, model, description, connector }: every field given matches, each exactly or by regex.
    public class FieldsMatch : OutputMatch {
        private struct Test {
            OutputField field;
            string? exact;
            Regex? regex;
        }

        private Test[] tests = {};

        public void add_exact (OutputField field, string value) {
            tests += Test () { field = field, exact = value };
        }

        public void add_regex (OutputField field, Regex value) {
            tests += Test () { field = field, regex = value };
        }

        public override bool matches (Output output) {
            foreach (unowned var t in tests) {
                unowned var value = t.field.value_of (output);
                if (t.regex != null ? !t.regex.match (value) : value != t.exact) return false;
            }
            return true;
        }
    }

    // `[m1, m2]`: any of them.
    public class AnyMatch : OutputMatch {
        private OutputMatch[] alternatives;

        public AnyMatch (OutputMatch[] alternatives) {
            this.alternatives = alternatives;
        }

        public override bool matches (Output output) {
            foreach (unowned var m in alternatives) if (m.matches (output)) return true;
            return false;
        }
    }

    // `out => boolean`.
    public class PredicateMatch : OutputMatch {
        private OutputPredicate predicate;

        public PredicateMatch (owned OutputPredicate predicate) {
            this.predicate = (owned) predicate;
        }

        public override bool matches (Output output) {
            return predicate (output);
        }
    }
}
