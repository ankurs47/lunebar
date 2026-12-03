namespace Lunebar {
    // Keeps one Bar per (output, matching spec) as outputs come and go (#21). Bars are built from
    // their spec each time, so a replugged output gets its layout back as configured.
    // Not JS API; public only so main.vala, compiled apart from lunebar-core, can reach it.
    [GIR (visible = false)]
    public class Bars : Object {
        public Gtk.Application app { get; construct; }

        private BarSpec[] specs;
        private GenericArray<Bar> bars = new GenericArray<Bar> ();
        private ListModel monitors;
        private uint reconcile_id = 0;
        private bool warned = false;

        public Bars (Gtk.Application app, BarSpec[] specs) {
            Object (app: app);
            this.specs = specs;
        }

        public void start () {
            // Without a hold the application quits when the last output (and so the last window)
            // goes, e.g. a laptop docked with its lid shut while monitors are switched.
            app.hold ();
            monitors = Gdk.Display.get_default ().get_monitors ();
            monitors.items_changed.connect (() => queue_reconcile ());
            reconcile ();
        }

        public Bar[] list () {
            return bars.data;
        }

        private void queue_reconcile () {
            if (reconcile_id != 0) return;
            reconcile_id = Idle.add (() => {
                reconcile_id = 0;
                reconcile ();
                return Source.REMOVE;
            });
        }

        private void reconcile () {
            var present = new GenericArray<Gdk.Monitor> ();
            for (uint i = 0; i < monitors.get_n_items (); i++) {
                var mon = (Gdk.Monitor) monitors.get_item (i);
                if (mon.valid) present.add (mon);
            }

            for (int i = bars.length - 1; i >= 0; i--) {
                var bar = bars[i];
                if (!present.find (bar.output.monitor)) {
                    bars.remove_index (i);
                    bar.destroy ();
                }
            }

            var outputs = new GenericArray<Output> ();
            foreach (var mon in present.data) {
                var output = new Output.for_monitor (mon);
                outputs.add (output);
                foreach (var spec in specs) {
                    if (has_bar (mon, spec) || !spec.output.matches (output)) continue;
                    add_bar (spec, output);
                }
            }

            if (bars.length == 0 && outputs.length > 0 && !warned) {
                warned = true;
                var names = new string[] {};
                foreach (var o in outputs.data) names += o.to_string ();
                warning ("no bar matches any connected output: %s", string.joinv (", ", names));
            }
        }

        private bool has_bar (Gdk.Monitor mon, BarSpec spec) {
            foreach (var bar in bars.data) {
                if (bar.output.monitor == mon && bar.spec == spec) return true;
            }
            return false;
        }

        private void add_bar (BarSpec spec, Output output) {
            debug ("bar %s on %s", spec.name, output.to_string ());
            var bar = new Bar (app, spec, output);
            // The compositor closed the surface (its output went, or it was disabled). Drop the
            // window; the next reconcile builds it again if the output is still there.
            bar.close_request.connect (() => {
                bars.remove (bar);
                queue_reconcile ();
                return false;
            });
            bars.add (bar);
            bar.present ();
        }
    }
}
