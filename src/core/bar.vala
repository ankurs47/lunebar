namespace Lunebar {
    public enum BarPosition { TOP, BOTTOM }

    public delegate Gtk.Widget BarContent (Output output);

    // One entry of the config's `bars` (config.md, "Bars"): the layer surface's settings and the
    // content built for each output it matches.
    public class BarSpec : Object {
        public string name { get; construct; }
        public OutputMatch output { get; set; default = OutputMatch.all (); }
        public BarPosition position { get; set; default = BarPosition.TOP; }
        // 0 lets the content's natural height (CSS) decide.
        public int height { get; set; default = 0; }
        public GtkLayerShell.Layer layer { get; set; default = GtkLayerShell.Layer.TOP; }
        public bool exclusive { get; set; default = true; }
        public int margin_top { get; set; }
        public int margin_right { get; set; }
        public int margin_bottom { get; set; }
        public int margin_left { get; set; }
        public string @namespace { get; set; default = "lunebar"; }
        public string[] classes { get; set; default = {}; }

        private BarContent content;

        public BarSpec (string name, owned BarContent content) {
            Object (name: name);
            this.content = (owned) content;
        }

        public Gtk.Widget build (Output output) {
            return content (output);
        }
    }

    // A bar on one output: a layer-shell window built from its spec.
    public class Bar : Gtk.ApplicationWindow {
        public BarSpec spec { get; construct; }
        public Output output { get; construct; }

        public Bar (Gtk.Application app, BarSpec spec, Output output) {
            Object (application: app, spec: spec, output: output);
        }

        construct {
            GtkLayerShell.init_for_window (this);
            GtkLayerShell.set_namespace (this, spec.namespace);
            GtkLayerShell.set_monitor (this, output.monitor);
            GtkLayerShell.set_layer (this, spec.layer);
            GtkLayerShell.set_keyboard_mode (this, GtkLayerShell.KeyboardMode.NONE);
            // The compositor closes the surface when its output goes; Bars then drops the window
            // rather than let gtk-layer-shell remap it onto another output.
            GtkLayerShell.set_respect_close (this, true);

            var edge = spec.position == BarPosition.TOP ? GtkLayerShell.Edge.TOP : GtkLayerShell.Edge.BOTTOM;
            GtkLayerShell.set_anchor (this, edge, true);
            GtkLayerShell.set_anchor (this, GtkLayerShell.Edge.LEFT, true);
            GtkLayerShell.set_anchor (this, GtkLayerShell.Edge.RIGHT, true);

            GtkLayerShell.set_margin (this, GtkLayerShell.Edge.TOP, spec.margin_top);
            GtkLayerShell.set_margin (this, GtkLayerShell.Edge.RIGHT, spec.margin_right);
            GtkLayerShell.set_margin (this, GtkLayerShell.Edge.BOTTOM, spec.margin_bottom);
            GtkLayerShell.set_margin (this, GtkLayerShell.Edge.LEFT, spec.margin_left);

            // The compositor adds the margin on the anchored edge to the zone.
            if (spec.exclusive) {
                GtkLayerShell.auto_exclusive_zone_enable (this);
            } else {
                GtkLayerShell.set_exclusive_zone (this, 0);
            }

            if (spec.height > 0) set_default_size (-1, spec.height);

            add_css_class ("bar");
            add_css_class (spec.name);
            foreach (var c in spec.classes) add_css_class (c);
            set_child (spec.build (output));
        }
    }
}
