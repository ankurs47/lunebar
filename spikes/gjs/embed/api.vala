// Lunebar's API, compiled into the executable and exposed to JS through introspection.
namespace Lunebar {
    public class Bar : Object {
        static Bar? instance = null;
        public static Bar get_default () { if (instance == null) instance = new Bar (); return instance; }
        public Gtk.Box box { get; set; }
        public string version { get; default = "0.1-spike"; }
    }
}
