// The API the bar exposes to config scripts, through GObject introspection (LbHost-1.0.typelib).
namespace LbHost {
    public class Host : Object {
        static Host? instance = null;
        public static Host get_default () { if (instance == null) instance = new Host (); return instance; }

        public Gtk.Box box { get; set; }
        public int generation { get; set; default = 0; }
        public signal void tick (int n);
        // Emitted before a reload: the outgoing config removes its timers and handlers.
        public signal void unload ();

        public HashTable<string, int> hits = new HashTable<string, int> (str_hash, str_equal);
        public void report (int gen, string kind) {
            var key = "%s:%d".printf (kind, gen);
            hits[key] = (hits.contains (key) ? hits[key] : 0) + 1;
        }
    }
}
