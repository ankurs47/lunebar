namespace Lunebar {
    // One compiled jq program, run by one thread at a time; it expects exactly one output.
    internal class JqProgram {
        private Jq.State state = new Jq.State ();
        private string[] messages = {};

        public JqProgram (string program) throws PickError {
            state.set_error_func (collect_message);
            var compiled = state.compile (program);
            state.set_error_func (null);
            if (!compiled) throw new PickError.COMPILE ("%s", string.joinv ("\n", messages));
        }

        // `json` reduced by the program, serialized as JSON.
        public string run (uint8[] json) throws PickError {
            var input = Jq.Value.parse ((char*) json, json.length);
            if (input.kind () == Jq.Kind.INVALID) {
                throw new PickError.PARSE ("not JSON: %s", take_text (input.message ()));
            }
            state.start (input);
            var first = state.next ();
            if (first.kind () == Jq.Kind.INVALID) throw end_error (first, "pick produced no output");
            var second = state.next ();
            if (second.kind () != Jq.Kind.INVALID) {
                first.free ();
                second.free ();
                throw new PickError.OUTPUT ("pick produced more than one output; wrap the program in [ ] to collect them");
            }
            if (second.copy ().has_message () || state.halted ()) {
                first.free ();
                throw end_error (second, "");
            }
            second.free ();
            return take_text (first.dump ());
        }

        // The error an invalid value ends the stream with (consumed): jq's message, a halt, or
        // `otherwise`.
        private PickError end_error (Jq.Value end, string otherwise) {
            if (end.copy ().has_message ()) return new PickError.RUN ("%s", take_text (end.message ()));
            end.free ();
            if (state.halted ()) return new PickError.RUN ("%s", halt_message ());
            return new PickError.OUTPUT ("%s; wrap the program in [ ] to collect a stream", otherwise);
        }

        private string halt_message () {
            var message = state.error_message ();
            if (message.kind () == Jq.Kind.INVALID) {
                message.free ();
                return "halted";
            }
            return take_text (message);
        }

        private void collect_message (Jq.Value message) {
            messages += take_text (message);
        }

        // A string's text, or any other value as JSON; consumes the value.
        private static string take_text (Jq.Value value) {
            if (value.kind () != Jq.Kind.STRING) return take_string (value.dump ());
            return take_string (value);
        }

        private static string take_string (Jq.Value text) {
            string result = text.string_value ();
            text.free ();
            return result;
        }
    }
}
