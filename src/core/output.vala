namespace Lunebar {
    // The fields a bar's `output` matches on. Unknown fields are empty strings, so a match against
    // them simply fails.
    public class Output : Object {
        public Gdk.Monitor? monitor { get; construct; }
        public string connector { get; construct; }
        public string make { get; construct; }
        public string model { get; construct; }
        public string description { get; construct; }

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

        public string to_string () {
            var parts = new GenericArray<string> ();
            foreach (var s in new string[] { make, model }) if (s != "") parts.add (s);
            return parts.length == 0 ? connector : "%s (%s)".printf (connector, string.joinv (" ", parts.data));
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
        private PatternSpec pattern;
        public string glob { get; construct; }

        public GlobMatch (string glob) {
            Object (glob: glob);
            pattern = new PatternSpec (glob);
        }

        public override bool matches (Output output) {
            return pattern.match_string (output.connector);
        }
    }

    // { make, model, description, connector }: every field given matches, each exactly or by regex.
    public class FieldsMatch : OutputMatch {
        private struct Field {
            string name;
            string? exact;
            Regex? regex;
        }

        private Field[] fields = {};

        public void exact (string field, string value) throws Error {
            check_field (field);
            fields += Field () { name = field, exact = value };
        }

        public void regex (string field, Regex value) throws Error {
            check_field (field);
            fields += Field () { name = field, regex = value };
        }

        private static void check_field (string field) throws Error {
            if (!(field in new string[] { "connector", "make", "model", "description" })) {
                throw new IOError.INVALID_ARGUMENT (
                    "{ %s } is not a match field (connector, make, model, description)", field
                );
            }
        }

        public override bool matches (Output output) {
            foreach (var f in fields) {
                string value;
                output.get (f.name, out value);
                if (f.regex != null ? !f.regex.match (value) : value != f.exact) return false;
            }
            return true;
        }
    }

    public class AnyMatch : OutputMatch {
        private OutputMatch[] alternatives;

        public AnyMatch (OutputMatch[] alternatives) {
            this.alternatives = alternatives;
        }

        public override bool matches (Output output) {
            foreach (var m in alternatives) if (m.matches (output)) return true;
            return false;
        }
    }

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
