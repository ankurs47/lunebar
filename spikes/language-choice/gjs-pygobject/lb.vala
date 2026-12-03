// A stand-in for Lunebar's API, written in Vala and exposed to GJS and PyGObject through GObject introspection.
namespace Lb {
    public class Api : Object {
        public string text { get; set; default = ""; }
        public signal void changed (string value);
        public int64 add_one (int64 x) { return x + 1; }
        public void emit (string v) { changed (v); }
    }
}
