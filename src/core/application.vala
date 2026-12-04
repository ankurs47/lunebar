namespace Lunebar {
    // The running bar: its outputs and the bars on them.
    [GIR (visible = false)]
    public class Application : Gtk.Application, BarFactory {
        private BarSpec[] specs;
        private Outputs outputs;
        private Bars bars;

        public Application (BarSpec[] specs) {
            // Single instance is a flock on the IPC socket (ipc.md), not D-Bus.
            Object (application_id: "dev.lunebar.Lunebar", flags: ApplicationFlags.NON_UNIQUE);
            this.specs = specs;
        }

        public override void startup () {
            base.startup ();
            // Without a hold the application quits when the last output, and so the last window,
            // goes: a laptop docked with its lid shut while monitors are switched.
            hold ();
        }

        public override void activate () {
            if (bars != null) return;
            outputs = new Outputs (Gdk.Display.get_default ());
            bars = new Bars (outputs.model, this, specs);
        }

        public BarHandle create (BarSpec spec, Output output) {
            var bar = new Bar (this, spec, output);
            bar.present ();
            return bar;
        }
    }
}
