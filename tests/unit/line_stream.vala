using Lunebar;
using Lunebar.Testing;

// What one stream delivered: its lines in order, and how it ended.
class Received {
    public string[] lines = {};
    public int batches;
    public bool ended;
    public string? error;

    public Received (LineStream stream) {
        stream.lines.connect (on_lines);
        stream.ended.connect (on_ended);
    }

    private void on_lines (string text) {
        batches++;
        foreach (unowned var line in text.split ("\n")) lines += line;
    }

    private void on_ended (string? error) {
        ended = true;
        this.error = error;
    }
}

Received run_child (string script, out Child child) throws Error {
    child = Child.spawn ({ "sh", "-c", script });
    var received = new Received (child);
    wait_until (() => received.ended);
    return received;
}

void test_splits_lines_and_ends_after_the_exit () throws Error {
    Child child;
    var received = run_child ("printf 'a\\nb\\r\\n\\n'; sleep 0.05; printf 'c'; exit 4", out child);
    assert_cmpstrv (received.lines, { "a", "b", "", "c" });
    assert_null (received.error);
    assert_cmpint (child.status, EQ, 4);
}

void test_many_lines_arrive_in_few_batches () throws Error {
    Child child;
    var received = run_child ("seq 1 20000", out child);
    assert_cmpint (received.lines.length, EQ, 20000);
    assert_cmpstr (received.lines[19999], EQ, "20000");
    assert_cmpint (received.batches, LT, 100);
}

void test_invalid_utf8_is_replaced () throws Error {
    Child child;
    var received = run_child ("printf 'ok\\377\\n'", out child);
    assert_cmpstr (received.lines[0], EQ, "ok\xef\xbf\xbd");
}

void test_writes_reach_stdin_in_order () throws Error {
    var child = Child.spawn ({ "head", "-n", "2" });
    var received = new Received (child);
    child.write ("one\n");
    child.write ("two\nthree\n");
    wait_until (() => received.ended);
    assert_cmpstrv (received.lines, { "one", "two" });
}

void test_close_terminates_without_ending () throws Error {
    var child = Child.spawn ({ "sleep", "30" });
    var received = new Received (child);
    child.close ();
    flush ();
    assert_false (received.ended);
}

void test_a_killed_child_reports_its_signal () throws Error {
    Child child;
    run_child ("kill -TERM $$", out child);
    assert_cmpint (child.status, EQ, 128 + ProcessSignal.TERM);
}

void test_environment_restores_gtk_theme_and_adds_extra () {
    var env = Child.environment ({ "A=1", "B=2" }, "Adwaita:dark", { "B=3", "C=x=y", "D" });
    assert_cmpstr (Environ.get_variable (env, "A"), EQ, "1");
    assert_cmpstr (Environ.get_variable (env, "B"), EQ, "3");
    assert_cmpstr (Environ.get_variable (env, "C"), EQ, "x=y");
    assert_cmpstr (Environ.get_variable (env, "D"), EQ, "");
    assert_cmpstr (Environ.get_variable (env, "GTK_THEME"), EQ, "Adwaita:dark");
    assert_null (Environ.get_variable (Child.environment ({}, null, {}), "GTK_THEME"));
}

void test_a_socket_that_is_not_there_fails_to_open () {
    Error? error = null;
    var done = false;
    LineStream.open_socket.begin ("/nonexistent/lunebar.sock", null, (_, res) => {
        try {
            LineStream.open_socket.end (res);
        } catch (Error e) {
            error = e.copy ();
        }
        done = true;
    });
    wait_until (() => done);
    assert_true (error != null);
}

int main (string[] args) {
    Test.init (ref args);
    add ("/line-stream/splits-lines-and-ends-after-the-exit", test_splits_lines_and_ends_after_the_exit);
    add ("/line-stream/many-lines-arrive-in-few-batches", test_many_lines_arrive_in_few_batches);
    add ("/line-stream/invalid-utf8-is-replaced", test_invalid_utf8_is_replaced);
    add ("/line-stream/writes-reach-stdin-in-order", test_writes_reach_stdin_in_order);
    add ("/line-stream/close-terminates-without-ending", test_close_terminates_without_ending);
    add ("/line-stream/a-killed-child-reports-its-signal", test_a_killed_child_reports_its_signal);
    Test.add_func ("/line-stream/environment", test_environment_restores_gtk_theme_and_adds_extra);
    Test.add_func ("/line-stream/missing-socket", test_a_socket_that_is_not_there_fails_to_open);
    return Test.run ();
}
