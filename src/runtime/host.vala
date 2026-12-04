namespace Lunebar {
    // What the embedded JS layer reads from Vala and reports back while the config loads. In the
    // API because the JS layer reaches it through `gi://Lunebar`; config code uses `bar`, never
    // this. Kept apart from Runtime, which owns the GJS context: JS holds this object, so if it were
    // the runtime, the two would keep each other alive.
    public class Host : Object {
        // The config folder: `--config`, else `lunebar` in $XDG_CONFIG_HOME.
        public string config_dir { get; construct; }

        private static unowned Host? running;
        private string[] tracked = {};

        // The config at `uri` (the user's init.js, or the built-in default) loaded and is valid.
        public signal void loaded (string uri);

        // Neither the user's config nor the default loaded.
        public signal void failed (string message);

        [GIR (visible = false)]
        public Host (string config_dir) {
            Object (config_dir: config_dir);
        }

        // The host of the config being run, for the JS layer.
        public static unowned Host? get_default () {
            return running;
        }

        [GIR (visible = false)]
        public void make_default () {
            running = this;
        }

        // A file to watch that GJS never loaded: a `bar.try_import` path that doesn't exist yet, or
        // a module that failed to compile.
        public void track_module (string path) {
            if (!(path in tracked)) tracked += path;
        }

        [GIR (visible = false)]
        public string[] tracked_modules () {
            return tracked;
        }

        public override void dispose () {
            if (running == this) running = null;
            base.dispose ();
        }
    }
}
