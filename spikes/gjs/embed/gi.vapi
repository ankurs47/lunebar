[CCode (cheader_filename = "girepository/girepository.h")]
namespace GI {
    [CCode (cname = "GIRepository", free_function = "g_object_unref")]
    [Compact] public class Repository {
        [CCode (cname = "gi_repository_dup_default")] public static Repository dup_default ();
        [CCode (cname = "gi_repository_load_typelib")] public unowned string load_typelib (Typelib typelib, int flags) throws GLib.Error;
    }
    [CCode (cname = "GITypelib", ref_function = "gi_typelib_ref", unref_function = "gi_typelib_unref")]
    [Compact] public class Typelib {
        [CCode (cname = "gi_typelib_new_from_bytes")] public static Typelib new_from_bytes (GLib.Bytes bytes) throws GLib.Error;
    }
}
