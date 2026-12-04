// The parts of libgirepository Lunebar uses: loading its own typelib from the binary's resources.
[CCode (cheader_filename = "girepository/girepository.h")]
namespace GI {
    [CCode (cname = "GIRepository", type_id = "gi_repository_get_type ()")]
    public class Repository : GLib.Object {
        [CCode (cname = "gi_repository_dup_default")]
        public static Repository dup_default ();
        [CCode (cname = "gi_repository_load_typelib")]
        public unowned string load_typelib (Typelib typelib, int flags) throws GLib.Error;
    }

    [CCode (cname = "GITypelib", ref_function = "gi_typelib_ref", unref_function = "gi_typelib_unref")]
    [Compact]
    public class Typelib {
        [CCode (cname = "gi_typelib_new_from_bytes")]
        public static Typelib new_from_bytes (GLib.Bytes bytes) throws GLib.Error;
    }
}
