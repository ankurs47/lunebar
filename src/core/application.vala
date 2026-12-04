namespace Lunebar {
    // The running bar: its outputs and the bars on them.
    [GIR (visible = false)]
    public class Application : Gtk.Application, BarFactory {
        // Null until the config gives them.
        private BarSpec[]? specs;
        private Outputs outputs;
        private Bars bars;
        // SIGTERM and SIGINT handlers, removed at shutdown so they don't keep the application alive.
        private uint[] quit_signals = {};

        public Application (BarSpec[]? specs = null) {
            // Single instance is a flock on the IPC socket (ipc.md), not D-Bus.
            Object (application_id: "dev.lunebar.Lunebar", flags: ApplicationFlags.NON_UNIQUE);
            this.specs = specs;
        }

        public override void startup () {
            base.startup ();
            // Without a hold the application quits when the last output, and so the last window,
            // goes: a laptop docked with its lid shut while monitors are switched.
            hold ();
            // A clean exit on systemd's stop or Ctrl-C: run() returns and everything is freed, which
            // leak checkers need too (tests/perf/valgrind.sh).
            quit_signals += Unix.signal_add (ProcessSignal.TERM, quit_on_signal);
            quit_signals += Unix.signal_add (ProcessSignal.INT, quit_on_signal);
        }

        public override void shutdown () {
            foreach (var id in quit_signals) Source.remove (id);
            quit_signals = {};
            if (bars != null) bars.discard_all ();
            Pick.release ();
            base.shutdown ();
        }

        private bool quit_on_signal () {
            quit ();
            return Source.CONTINUE;
        }

        // The config's bars, which may come before or after activation; once.
        public void place_from (Runtime runtime) {
            if (specs != null) return;
            specs = runtime.placed_bars ();
            show_bars ();
        }

        public override void activate () {
            if (outputs != null) return;
            outputs = new Outputs (Gdk.Display.get_default ());
            show_bars ();
        }

        private void show_bars () {
            if (bars != null || specs == null || outputs == null) return;
            bars = new Bars (outputs.model, this, specs);
        }

        public BarHandle create (BarSpec spec, Output output) {
            var bar = new Bar (this, spec, output);
            bar.present ();
            return bar;
        }
    }
}
