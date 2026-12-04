namespace Lunebar.Testing {
    // One structured message as the writer received it.
    public class LoggedMessage {
        public LogLevelFlags level;
        public string message = "";
        // Every field as `KEY=value` lines, in the order they came.
        public string fields = "";
    }

    // Records Lunebar's messages in place of the real writer, so tests can check what was logged
    // (GLib's Test.expect_message doesn't see structured messages). Other domains' messages go on
    // to GLib's default writer, so a GTK critical still fails the test. Make one per process,
    // before any test runs: GLib allows one writer.
    public class LogCapture {
        public GenericArray<LoggedMessage> messages = new GenericArray<LoggedMessage> ();

        public LogCapture () {
            GLib.Log.set_writer_func (record);
        }

        public LoggedMessage? last {
            get { return messages.length > 0 ? messages[messages.length - 1] : null; }
        }

        public void clear () {
            messages.length = 0;
        }

        // How many messages at `level` match the glob `pattern`.
        public uint count (LogLevelFlags level, string pattern) {
            var spec = new PatternSpec (pattern);
            uint n = 0;
            foreach (unowned var m in messages) {
                if ((m.level & level) != 0 && spec.match_string (m.message)) n++;
            }
            return n;
        }

        private LogWriterOutput record (LogLevelFlags flags, GLib.LogField[] fields) {
            var m = new LoggedMessage () { level = flags };
            string? domain = null;
            foreach (unowned var f in fields) {
                unowned string value = (string) f.value;
                if (f.key == "MESSAGE") m.message = value;
                if (f.key == "GLIB_DOMAIN") domain = value;
                m.fields += "%s=%s\n".printf (f.key, value);
            }
            if (!Lunebar.Log.is_lunebar (domain)) return GLib.Log.writer_default (flags, fields);
            messages.add (m);
            return LogWriterOutput.HANDLED;
        }
    }
}
