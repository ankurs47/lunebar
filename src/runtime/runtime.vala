namespace Lunebar {
    private delegate void ModuleResolved (string uri);

    // module_hook.cpp
    [CCode (cname = "lunebar_module_hook_install", cheader_filename = "runtime/module_hook.h")]
    private extern void install_module_hook (Gjs.Context context, ModuleResolved resolved);

    // The embedded JS runtime: one GJS context that runs the config (`init.js`), with the JS layer
    // importable as `lunebar`.
    [GIR (visible = false)]
    public class Runtime : Object {
        public const string JS = "resource:///dev/lunebar/js/";
        private const string BOOT = JS + "lunebar/boot.js";

        public string config_dir { get; construct; }

        private Host host;
        private Gjs.Context? context;
        // The paths of the config's modules GJS loaded, in the order they resolved.
        private string[] loaded = {};
        private SourceFunc? resume;
        private string? loaded_uri;
        private string? failure;

        public Runtime (File config_dir) {
            Object (config_dir: config_dir.get_path ());
        }

        construct {
            host = new Host (config_dir);
            host.loaded.connect (on_loaded);
            host.failed.connect (on_failed);
        }

        // Runs the config, the user's or else the built-in default, until its default export is
        // validated; returns the URI of the one that loaded. Once per runtime.
        public async string load () throws Error {
            assert (context == null);
            host.make_default ();
            context = new Gjs.Context ();
            // The context is freed before this runtime, so the unowned method target is safe.
            install_module_hook (context, on_module_resolved);
            context.register_module ("lunebar", JS + "lunebar/index.js");
            context.register_module (BOOT, BOOT);
            resume = load.callback;
            uint8 code;
            context.eval_module (BOOT, out code);
            yield;
            if (failure != null) throw new ConfigError.INVALID ("%s", failure);
            return loaded_uri;
        }

        // The files to watch for restart on change, each once: `init.js` (even when missing, so
        // creating it starts the user's config), every config module GJS loaded, and what the JS
        // layer tracked (`bar.try_import` paths, missing ones included, and files that failed to
        // compile, which never resolve).
        public string[] module_files () {
            string[] files = { Path.build_filename (config_dir, "init.js") };
            foreach (unowned var path in loaded) {
                if (!(path in files)) files += path;
            }
            foreach (unowned var path in host.tracked_modules ()) {
                if (!(path in files)) files += path;
            }
            return files;
        }

        // Built-in modules (`resource:///`, `gi://`) aren't the config's.
        private void on_module_resolved (string uri) {
            if (!uri.has_prefix ("file://")) return;
            var path = File.new_for_uri (uri).get_path ();
            if (path != null && !(path in loaded)) loaded += path;
        }

        private void on_loaded (string uri) {
            loaded_uri = uri;
            finish ();
        }

        private void on_failed (string message) {
            failure = message;
            finish ();
        }

        // Resumes `load` from the main loop, not inside the JS call that reported.
        private void finish () {
            if (resume != null) Idle.add ((owned) resume);
        }

        public override void dispose () {
            context = null;
            base.dispose ();
        }
    }
}
