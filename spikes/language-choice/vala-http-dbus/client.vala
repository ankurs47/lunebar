// libsoup 3 client from Vala: sequential and parallel async requests, plus json-glib parsing.
double ms (int64 t) { return (get_monotonic_time () - t) / 1000.0; }

async Bytes fetch (Soup.Session s, string path) throws Error {
    var msg = new Soup.Message ("GET", "http://127.0.0.1:18765" + path);
    return yield s.send_and_read_async (msg, Priority.DEFAULT, null);
}

async void run (MainLoop loop) {
    try {
        var s = new Soup.Session ();
        var t = get_monotonic_time ();
        yield fetch (s, "/event");
        print ("%-50s %8.3f ms\n", "first request (opens the connection)", ms (t));

        int n = 2000;
        t = get_monotonic_time ();
        for (int i = 0; i < n; i++) yield fetch (s, "/event");
        print ("%-50s %8.1f us\n", "sequential request, 1.2 KB, keep-alive", ms (t) * 1000 / n);

        t = get_monotonic_time ();
        for (int i = 0; i < n / 4; i++) yield fetch (s, "/gh");
        print ("%-50s %8.1f us\n", "sequential request, 33 KB", ms (t) * 4000 / n);

        // 10 requests at once, n/10 times: the bar.all case
        t = get_monotonic_time ();
        for (int r = 0; r < n / 10; r++) {
            int pending = 10;
            SourceFunc cb = run.callback;
            for (int i = 0; i < 10; i++) fetch.begin (s, "/event", (o, res) => {
                try { fetch.end (res); } catch (Error e) {}
                if (--pending == 0) Idle.add ((owned) cb);
            });
            yield;
        }
        print ("%-50s %8.1f us\n", "10 parallel requests, per batch", ms (t) * 1000 / (n / 10));

        var gh = yield fetch (s, "/gh");
        var ev = yield fetch (s, "/event");
        var p = new Json.Parser ();
        t = get_monotonic_time ();
        for (int i = 0; i < n * 5; i++) p.load_from_data ((string) ev.get_data (), (ssize_t) ev.get_size ());
        print ("%-50s %8.1f us\n", "json-glib parse, 1.2 KB event", ms (t) * 1000 / (n * 5));
        t = get_monotonic_time ();
        for (int i = 0; i < n / 4; i++) p.load_from_data ((string) gh.get_data (), (ssize_t) gh.get_size ());
        print ("%-50s %8.1f us\n", "json-glib parse, 33 KB GitHub page", ms (t) * 4000 / n);
        var title = p.get_root ().get_array ().get_object_element (0).get_object_member ("subject").get_string_member ("title");
        print ("check: %s\n", title);
    } catch (Error e) { printerr ("error: %s\n", e.message); }
    loop.quit ();
}

int main () {
    var loop = new MainLoop ();
    run.begin (loop);
    loop.run ();
    return 0;
}
