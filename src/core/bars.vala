namespace Lunebar {
    // A bar as Bars sees it: in the bar, a layer-shell window; in tests, a fake.
    [GIR (visible = false)]
    public interface BarHandle : Object {
        // Takes the bar down for good.
        public abstract void discard ();

        // The compositor closed the bar's surface (its output went, or it was disabled).
        public signal void closed ();
    }

    [GIR (visible = false)]
    public interface BarFactory : Object {
        public abstract BarHandle create (BarSpec spec, Output output);
    }

    // Keeps one bar per (output, matching spec) as outputs come and go (#21). Bars are built from
    // their spec each time, so a replugged output gets its layout back as configured.
    [GIR (visible = false)]
    public class Bars : Object {
        private class Placement {
            public BarSpec spec;
            public Output output;
            public BarHandle bar;
        }

        public ListModel outputs { get; construct; }
        public BarFactory factory { get; construct; }

        private BarSpec[] specs;
        private GenericArray<Placement> placed = new GenericArray<Placement> ();
        private uint idle_id = 0;
        private bool warned = false;

        public uint length {
            get { return placed.length; }
        }

        public Bars (ListModel outputs, BarFactory factory, BarSpec[] specs) {
            Object (outputs: outputs, factory: factory);
            this.specs = specs;
            outputs.items_changed.connect (reconcile);
            reconcile ();
        }

        ~Bars () {
            if (idle_id != 0) Source.remove (idle_id);
        }

        // The bars on an output, in spec order.
        public BarHandle[] on (Output output) {
            BarHandle[] found = {};
            foreach (unowned var spec in specs) {
                var p = find (output, spec);
                if (p != null) found += p.bar;
            }
            return found;
        }

        private void reconcile () {
            var present = new GenericSet<Output> (direct_hash, direct_equal);
            for (uint i = 0; i < outputs.get_n_items (); i++) present.add ((Output) outputs.get_item (i));

            for (int i = placed.length - 1; i >= 0; i--) {
                if (!present.contains (placed[i].output)) unplace (placed[i]);
            }

            for (uint i = 0; i < outputs.get_n_items (); i++) {
                var output = (Output) outputs.get_item (i);
                foreach (unowned var spec in specs) {
                    if (find (output, spec) == null && spec.output.matches (output)) place (spec, output);
                }
            }

            if (placed.length == 0 && outputs.get_n_items () > 0 && !warned) {
                warned = true;
                string[] seen = {};
                for (uint i = 0; i < outputs.get_n_items (); i++) {
                    seen += ((Output) outputs.get_item (i)).to_string ();
                }
                warning ("no bar matches any connected output: %s", string.joinv (", ", seen));
            }
        }

        private Placement? find (Output output, BarSpec spec) {
            foreach (unowned var p in placed) {
                if (p.output == output && p.spec == spec) return p;
            }
            return null;
        }

        private void place (BarSpec spec, Output output) {
            debug ("bar %s on %s", spec.name, output.to_string ());
            var p = new Placement () { spec = spec, output = output, bar = factory.create (spec, output) };
            // A method, not a closure: Vala connects it without a reference to this, so bars never
            // keep their manager alive.
            p.bar.closed.connect (on_closed);
            placed.add (p);
        }

        // Owned: removing p from the array would otherwise free it here.
        private void unplace (owned Placement p) {
            placed.remove (p);
            p.bar.closed.disconnect (on_closed);
            p.bar.discard ();
        }

        // Drops the bar, and on the next idle rebuilds it if its output is still here. Not at once:
        // the compositor may be about to remove the output too.
        private void on_closed (BarHandle bar) {
            foreach (unowned var p in placed) {
                if (p.bar == bar) {
                    unplace (p);
                    break;
                }
            }
            if (idle_id == 0) idle_id = Idle.add (reconcile_later (this));
        }

        // Static, so the callback holds a weak reference: a pending rebuild doesn't keep Bars alive,
        // and ~Bars cancels it.
        private static SourceFunc reconcile_later (Bars bars) {
            var target = new WeakTarget (bars);
            return () => {
                var self = target.get () as Bars;
                if (self != null) {
                    self.idle_id = 0;
                    self.reconcile ();
                }
                return Source.REMOVE;
            };
        }

        private class WeakTarget {
            private WeakRef @ref;

            public WeakTarget (Object target) {
                @ref = WeakRef (target);
            }

            public Object? get () {
                return @ref.get ();
            }
        }
    }
}
