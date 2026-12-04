using Lunebar;
using Lunebar.Testing;

const string RESOURCES = "resource:///dev/lunebar/";

// One context for the process: GJS can't load GTK into a second one (AGENTS.md).
Gjs.Context? context;

void test_resources_carry_the_js () throws Error {
    foreach (var path in new string[] { "js/lunebar/index.js", "js/default/init.js" }) {
        var bytes = resources_lookup_data ("/dev/lunebar/" + path, ResourceLookupFlags.NONE);
        assert_true (bytes.get_size () > 0);
    }
}

// The GIR names no shared library, so a constructor called from JS only works if GJS finds its
// symbol in this executable.
void test_gjs_reaches_the_binary () throws Error {
    int status;
    var ok = context.eval ("""
        const Lunebar = imports.gi.Lunebar;
        if (Lunebar.VERSION !== '%s') throw new Error(`VERSION is ${Lunebar.VERSION}`);
        if (!Lunebar.GlobMatch.new('DP-*').matches(Lunebar.Output.new('DP-3', '', '', '')))
            throw new Error('GlobMatch from JS did not match');
    """.printf (VERSION), -1, "<test>", out status);
    assert_true (ok);
}

void test_resource_modules_import () throws Error {
    context.register_module ("lunebar", RESOURCES + "js/lunebar/index.js");
    uint8 code;
    assert_true (context.eval_module ("lunebar", out code));
    assert_cmpuint (code, EQ, 0);
}

int main (string[] args) {
    Test.init (ref args);
    try {
        ApiTypelib.register ();
    } catch (Error e) {
        error ("register: %s", e.message);
    }
    context = new Gjs.Context ();
    add ("/api-typelib/resources-carry-the-js", test_resources_carry_the_js);
    add ("/api-typelib/gjs-reaches-the-binary", test_gjs_reaches_the_binary);
    add ("/api-typelib/resource-modules-import", test_resource_modules_import);
    var status = Test.run ();
    // Disposed before exit so LeakSanitizer sees mozjs's memory freed.
    context = null;
    return status;
}
