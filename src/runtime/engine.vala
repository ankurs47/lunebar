namespace Lunebar {
    private delegate void ModuleResolved (string uri);

    // module_hook.cpp
    [CCode (cname = "lunebar_module_hook_install", cheader_filename = "runtime/module_hook.h")]
    private extern void install_module_hook (Gjs.Context context, ModuleResolved resolved);

    // The one GJS context: it runs boot.js, which loads the config and drives the rest through
    // `runtime`, with the JS layer importable as 'lunebar'. Freeing the engine frees the context.
    [GIR (visible = false)]
    public class Engine : Object {
        public const string JS = "resource:///dev/lunebar/js/";
        private const string BOOT = JS + "lunebar/boot.js";

        public Runtime runtime { get; construct; }

        private Gjs.Context? context;

        public Engine (Runtime runtime) {
            Object (runtime: runtime);
        }

        // Runs boot.js, which carries on from the main loop. Once per engine.
        public void start () throws Error {
            uint8 code;
            open ();
            context.register_module (BOOT, BOOT);
            context.eval_module (BOOT, out code);
        }

        // For `lunebar --test`: runs the JS test module `file` instead of boot.js, until it and its
        // top-level awaits finish; returns its exit status, which `System.exit()` sets (77 skips a
        // test that needs a display). Once per engine.
        public uint8 run_test (File file) throws Error {
            uint8 code = 0;
            open ();
            context.register_module (file.get_uri (), file.get_uri ());
            try {
                context.eval_module (file.get_uri (), out code);
            } catch (Gjs.Error.SYSTEM_EXIT e) {
                return code;
            }
            return code;
        }

        private void open () throws Error {
            assert (context == null);
            runtime.make_default ();
            context = new Gjs.Context ();
            install_module_hook (context, runtime.module_resolved);
            context.register_module ("lunebar", JS + "lunebar/index.js");
        }

        public override void dispose () {
            context = null;
            base.dispose ();
        }
    }
}
