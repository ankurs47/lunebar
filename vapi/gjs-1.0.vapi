// The parts of libgjs Lunebar uses: one context, evaluating scripts and modules.
[CCode (cheader_filename = "gjs/gjs.h")]
namespace Gjs {
    // SYSTEM_EXIT is a module calling `System.exit()`; the exit status comes back separately.
    [CCode (cname = "GjsError", cprefix = "GJS_ERROR_")]
    public errordomain Error {
        FAILED,
        SYSTEM_EXIT;
        [CCode (cname = "gjs_error_quark")]
        public static GLib.Quark quark ();
    }

    [CCode (cname = "GjsContext", type_id = "gjs_context_get_type ()")]
    public class Context : GLib.Object {
        [CCode (cname = "gjs_context_new", has_construct_function = false)]
        public Context ();
        [CCode (cname = "gjs_context_eval")]
        public bool eval (string script, ssize_t len, string filename, out int exit_status) throws GLib.Error;
        [CCode (cname = "gjs_context_register_module")]
        public bool register_module (string identifier, string uri) throws GLib.Error;
        [CCode (cname = "gjs_context_eval_module")]
        public bool eval_module (string identifier, out uint8 exit_code) throws GLib.Error;
        [CCode (cname = "gjs_context_gc")]
        public void gc ();
    }
}
