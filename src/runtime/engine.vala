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
            assert (context == null);
            runtime.make_default ();
            context = new Gjs.Context ();
            install_module_hook (context, runtime.module_resolved);
            context.register_module ("lunebar", JS + "lunebar/index.js");
            context.register_module (BOOT, BOOT);
            uint8 code;
            context.eval_module (BOOT, out code);
        }

        public override void dispose () {
            context = null;
            base.dispose ();
        }
    }
}
