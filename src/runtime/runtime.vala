namespace Lunebar {
    // What the embedded JS layer reads from Vala and tells it while it runs the config. JS drives:
    // boot.js loads the config and hands results here, and Vala reacts to them. In the API because
    // the JS layer reaches it through `gi://Lunebar`; config code imports from 'lunebar' instead.
    // The GJS context lives in Engine, not here: JS holds this object, so if it owned the context
    // the two would keep each other alive.
    public class Runtime : Object {
        // The config folder: `--config`, else `lunebar` in $XDG_CONFIG_HOME.
        public string config_dir { get; construct; }

        // The config that loaded and is running, the user's init.js or the built-in default, as a
        // URI; null until one has.
        public string? config_uri { get; set; }

        // The running config's theme name (theming.md), set again when a theme signal changes, and
        // whether the base stylesheet goes under it (`base_style`); boot.js sets them before
        // placing bars.
        public string theme { get; set; default = "default"; }
        public bool base_style { get; set; default = true; }

        // boot.js placed the config's bars (`placed_bars`).
        public signal void bars_placed ();

        private static unowned Runtime? running;
        private BarSpec[] bars = {};
        // The config's modules GJS loaded, in the order they resolved, then the files JS tracked.
        private string[] loaded = {};
        private string[] tracked = {};

        [GIR (visible = false)]
        public Runtime (File config_dir) {
            Object (config_dir: config_dir.get_path ());
        }

        // The runtime of the config being run, for the JS layer.
        public static unowned Runtime? get_default () {
            return running;
        }

        [GIR (visible = false)]
        public void make_default () {
            running = this;
        }

        // From boot.js, once the config has run: the bars to put on outputs.
        public void place_bars (BarSpec[] specs) {
            bars = specs;
            bars_placed ();
        }

        [GIR (visible = false)]
        public BarSpec[] placed_bars () {
            return bars;
        }

        // Drops the specs, whose content functions live in the JS context, before it goes.
        [GIR (visible = false)]
        public void release_bars () {
            bars = {};
        }

        // A file to watch that GJS never loaded: a `try_import` path that doesn't exist yet, or a
        // module that failed to compile.
        public void track_module (string path) {
            if (!(path in tracked)) tracked += path;
        }

        // From the module hook: a module GJS resolved. Built-in ones (`resource:///`, `gi://`)
        // aren't the config's.
        [GIR (visible = false)]
        public void module_resolved (string uri) {
            if (!uri.has_prefix ("file://")) return;
            var path = File.new_for_uri (uri).get_path ();
            if (path != null && !(path in loaded)) loaded += path;
        }

        // The files to watch for restart on change (#28), each once: `init.js` (even when missing,
        // so creating it starts the user's config), every config module GJS loaded, and the
        // tracked files.
        [GIR (visible = false)]
        public string[] module_files () {
            string[] files = { Path.build_filename (config_dir, "init.js") };
            foreach (unowned var path in loaded) {
                if (!(path in files)) files += path;
            }
            foreach (unowned var path in tracked) {
                if (!(path in files)) files += path;
            }
            return files;
        }

        public override void dispose () {
            if (running == this) running = null;
            base.dispose ();
        }
    }
}
