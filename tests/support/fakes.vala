// Fakes for Lunebar's seams, so unit tests run without a display or a compositor. Add one here when
// a new interface is introduced (a backend, a service's daemon proxy), not in the test using it.
namespace Lunebar.Testing {
    // A bar that records what was done to it.
    public class FakeBar : Object, BarHandle {
        public BarSpec spec { get; construct; }
        public Output output { get; construct; }
        public bool discarded { get; private set; }

        public FakeBar (BarSpec spec, Output output) {
            Object (spec: spec, output: output);
        }

        public void discard () {
            assert_false (discarded);
            discarded = true;
        }
    }

    public class FakeBarFactory : Object, BarFactory {
        public GenericArray<FakeBar> made { get; default = new GenericArray<FakeBar> (); }

        public BarHandle create (BarSpec spec, Output output) {
            var bar = new FakeBar (spec, output);
            made.add (bar);
            return bar;
        }

        // Bars made and not yet discarded.
        public uint live () {
            uint n = 0;
            foreach (unowned var b in made) if (!b.discarded) n++;
            return n;
        }
    }

    // The connected outputs, as Outputs.model presents them, plugged and unplugged by name.
    public class FakeOutputs : Object {
        private ListStore store = new ListStore (typeof (Output));

        public ListModel model {
            get { return store; }
        }

        public FakeOutputs (string[] connectors = {}) {
            foreach (unowned var c in connectors) plug (c);
        }

        public Output plug (string connector, string make = "", string model = "") {
            var output = new Output (connector, make, model);
            store.append (output);
            return output;
        }

        // Plugs before the output at `position`, to test changes in the middle of the list.
        public Output plug_at (uint position, string connector) {
            var output = new Output (connector);
            store.insert (position, output);
            return output;
        }

        public void unplug (string connector) {
            for (uint i = 0; i < store.get_n_items (); i++) {
                if (((Output) store.get_item (i)).connector == connector) {
                    store.remove (i);
                    return;
                }
            }
            error ("unplug: no output %s", connector);
        }

        public void unplug_all () {
            store.remove_all ();
        }
    }

    // A display's style providers, in the order they were added, with their priorities.
    public class FakeStyleTarget : Object, StyleTarget {
        public GenericArray<Gtk.StyleProvider> providers { get; default = new GenericArray<Gtk.StyleProvider> (); }
        private HashTable<Gtk.StyleProvider, uint> priorities = new HashTable<Gtk.StyleProvider, uint> (null, null);

        public void add (Gtk.StyleProvider provider, uint priority) {
            providers.add (provider);
            priorities[provider] = priority;
        }

        public void remove (Gtk.StyleProvider provider) {
            assert_true (providers.remove (provider));
            priorities.remove (provider);
        }

        // The priority of the provider at `i`.
        public uint priority (uint i) {
            return priorities[providers[i]];
        }

        // The CSS of the provider at `i`, as GTK prints it back.
        public string css (uint i) {
            return ((Gtk.CssProvider) providers[i]).to_string ();
        }

        // The CSS of the one provider at priority `level`; "" if there is none.
        public string css_at (uint level) {
            string? found = null;
            for (uint i = 0; i < providers.length; i++) {
                if (priority (i) != level) continue;
                assert_null (found);
                found = css (i);
            }
            return found ?? "";
        }
    }

    // A bar spec with placeholder content, optionally limited to outputs matching a connector glob.
    public BarSpec spec (string name, string glob = "*") {
        var s = new BarSpec (name, (o) => new Gtk.Label (null));
        s.output = new GlobMatch (glob);
        return s;
    }
}
