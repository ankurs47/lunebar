namespace Lunebar {
    // Lunebar's own introspection data, carried in the binary's resources so GJS needs no
    // installed typelib (architecture.md, "Source layout and internals").
    [GIR (visible = false)]
    [Compact]
    public class ApiTypelib {
        public const string PATH = "/dev/lunebar/Lunebar-1.0.typelib";

        // Registers the typelib with the default repository, where `gi://Lunebar` finds it. The
        // GIR names no shared library, so GJS resolves its symbols in the running executable.
        public static void register () throws Error {
            var bytes = resources_lookup_data (PATH, ResourceLookupFlags.NONE);
            GI.Repository.dup_default ().load_typelib (GI.Typelib.new_from_bytes (bytes), 0);
        }
    }
}
