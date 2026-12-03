// Helpers for GLib.Test-based unit tests. Every unit test links this library (tests/meson.build).
namespace Lunebar.Testing {
    public delegate void TestFunc () throws Error;

    // Test.add_func for tests that may throw: an error fails the test with its message.
    public void add (string path, owned TestFunc test) {
        Test.add_data_func (path, () => {
            try {
                test ();
            } catch (Error e) {
                error ("%s: %s", path, e.message);
            }
        });
    }

    // Runs everything pending on the main context: idle callbacks, timeouts already due.
    public void flush () {
        while (MainContext.default ().iteration (false)) {}
    }

    // Runs the main context until `done` holds, failing after `timeout_ms`; for async code.
    public delegate bool Condition ();

    public void wait_until (owned Condition done, uint timeout_ms = 2000) {
        var deadline = get_monotonic_time () + timeout_ms * 1000;
        while (!done ()) {
            if (get_monotonic_time () > deadline) error ("timed out after %u ms", timeout_ms);
            MainContext.default ().iteration (false);
            Thread.usleep (1000);
        }
    }
}
