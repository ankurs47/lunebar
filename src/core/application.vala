namespace Lunebar {
    // The running bar: its outputs and the bars on them.
    [GIR (visible = false)]
    public class Application : Gtk.Application, BarFactory {
        // Null until the config gives them.
        private BarSpec[]? specs;
        private Outputs outputs;
        private Bars bars;
        private Styles? styles;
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
            ThemePin.apply (Gtk.Settings.get_default ());
            // A clean exit on systemd's stop or Ctrl-C: run() returns and everything is freed, which
            // leak checkers need too (tests/perf/valgrind.sh).
            quit_signals += Unix.signal_add (ProcessSignal.TERM, quit_on_signal);
            quit_signals += Unix.signal_add (ProcessSignal.INT, quit_on_signal);
        }

        public override void shutdown () {
            foreach (var id in quit_signals) Source.remove (id);
            quit_signals = {};
            if (bars != null) bars.discard_all ();
            styles = null;
            Pick.release ();
            base.shutdown ();
        }

        private bool quit_on_signal () {
            quit ();
            return Source.CONTINUE;
        }

        // The config's styles and bars, which may come before or after activation; once.
        public void place_from (Runtime runtime) {
            if (specs != null) return;
            load_styles (runtime);
            specs = runtime.placed_bars ();
            show_bars ();
        }

        // Before the bars, so they first appear styled.
        private void load_styles (Runtime runtime) {
            var target = new DisplayStyles (Gdk.Display.get_default ());
            styles = new Styles (target, File.new_for_path (runtime.config_dir), runtime.theme, runtime.base_style);
            // A theme given as a signal changes at runtime.
            runtime.bind_property ("theme", styles, "theme");
            Gtk.Settings.get_default ().bind_property ("gtk-interface-color-scheme", styles, "color-scheme",
                                                       BindingFlags.SYNC_CREATE, same_value);
        }

        // GTK's colour scheme as Lunebar's ColorScheme, which has the same values.
        private static bool same_value (Binding binding, Value from, ref Value to) {
            to.set_enum (from.get_enum ());
            return true;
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
