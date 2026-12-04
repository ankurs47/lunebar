using Lunebar;
using Lunebar.Testing;

// The outcome of one Pick.reduce, filled in when the caller resumes.
class Reduced {
    public bool done;
    public string? result;
    public Error? error;
}

Reduced reduce_async (string program, string json) {
    var reduced = new Reduced ();
    Pick.reduce.begin (program, new Bytes (json.data), null, (_, res) => {
        try {
            reduced.result = Pick.reduce.end (res);
        } catch (Error e) {
            reduced.error = e.copy ();
        }
        reduced.done = true;
    });
    return reduced;
}

Reduced reduce (string program, string json) {
    var reduced = reduce_async (program, json);
    wait_until (() => reduced.done);
    return reduced;
}

void test_reduces_to_one_json_value () {
    var reduced = reduce ("[.[] | { id, n: .name }]", """[{"id":1,"name":"a","x":0},{"id":2,"name":"b"}]""");
    assert_no_error (reduced.error);
    assert_cmpstr (reduced.result, EQ, """[{"id":1,"n":"a"},{"id":2,"n":"b"}]""");
    assert_cmpstr (reduce (".missing", "{}").result, EQ, "null");
    assert_cmpstr (reduce (".", "\"text\"").result, EQ, "\"text\"");
}

void test_a_program_that_does_not_compile_is_a_compile_error () {
    var reduced = reduce ("[.[] | ", "[]");
    assert_true (reduced.error is PickError.COMPILE);
    assert_true ("syntax error" in reduced.error.message);
    assert_true ("compile error" in reduce ("nope(1)", "[]").error.message);
}

void test_a_payload_that_is_not_json_is_a_parse_error () {
    var reduced = reduce (".", "{ not json");
    assert_true (reduced.error is PickError.PARSE);
    assert_true (reduced.error.message.has_prefix ("not JSON: "));
}

void test_failing_on_the_payload_is_a_run_error () {
    var reduced = reduce (".a + 1", """{"a":"text"}""");
    assert_true (reduced.error is PickError.RUN);
    assert_true ("cannot be added" in reduced.error.message);
    assert_cmpstr (reduce ("error(\"bad\")", "{}").error.message, EQ, "bad");
    assert_cmpstr (reduce ("1, error(\"late\")", "{}").error.message, EQ, "late");
    assert_cmpstr (reduce ("\"stopped\" | halt_error", "{}").error.message, EQ, "stopped");
}

void test_no_output_or_several_suggest_collecting () {
    var none = reduce ("empty", "{}");
    assert_true (none.error is PickError.OUTPUT);
    assert_cmpstr (none.error.message, EQ, "pick produced no output; wrap the program in [ ] to collect a stream");
    var several = reduce (".[]", "[1,2]");
    assert_true (several.error is PickError.OUTPUT);
    assert_cmpstr (
        several.error.message, EQ, "pick produced more than one output; wrap the program in [ ] to collect them"
    );
}

void test_a_program_runs_again_after_failing () {
    assert_true (reduce (".a + 1", """{"a":"x"}""").error != null);
    assert_cmpstr (reduce (".a + 1", """{"a":1}""").result, EQ, "2");
    assert_true (reduce (".[]", "[1,2]").error != null);
    assert_cmpstr (reduce (".[]", "[3]").result, EQ, "3");
}

// Many jobs of one program at once each get their own jq_state; sharing one would mix results.
void test_concurrent_jobs_get_their_own_state () {
    var jobs = new GenericArray<Reduced> ();
    for (var i = 0; i < 64; i++) jobs.add (reduce_async ("[.[] | . * 2] | add", "[%d,%d]".printf (i, i)));
    wait_until (() => {
        foreach (var job in jobs) if (!job.done) return false;
        return true;
    }, 10000);
    for (var i = 0; i < jobs.length; i++) {
        assert_no_error (jobs[i].error);
        assert_cmpstr (jobs[i].result, EQ, (i * 4).to_string ());
    }
}

// A payload like the one measured in #117: 100,000 rows, about 4.8 MB.
string large_payload () {
    var json = new StringBuilder ("[");
    for (var i = 0; i < 100000; i++) {
        if (i > 0) json.append_c (',');
        json.append_printf ("""{"id":%d,"name":"row %d","value":%d.5}""", i, i, i);
    }
    json.append_c (']');
    return json.str;
}

void test_a_large_payload_does_not_stall_the_main_loop () {
    var json = large_payload ();
    int64 longest_gap = 0;
    var last = get_monotonic_time ();
    // Below idle priority, or the always-due tick would starve the pool's resume.
    var id = Timeout.add_full (Priority.LOW, 1, () => {
        var now = get_monotonic_time ();
        longest_gap = int64.max (longest_gap, now - last);
        last = now;
        return Source.CONTINUE;
    });
    var reduced = reduce ("[.[] | select(.id % 25000 == 0) | .id]", json);
    Source.remove (id);
    assert_no_error (reduced.error);
    assert_cmpstr (reduced.result, EQ, "[0,25000,50000,75000]");
    // A frame; the parse alone takes longer than that, on the pool.
    assert_cmpint ((int) longest_gap, LT, 16000);
}

int main (string[] args) {
    Test.init (ref args);
    Test.add_func ("/pick/reduce", test_reduces_to_one_json_value);
    Test.add_func ("/pick/compile-error", test_a_program_that_does_not_compile_is_a_compile_error);
    Test.add_func ("/pick/parse-error", test_a_payload_that_is_not_json_is_a_parse_error);
    Test.add_func ("/pick/run-error", test_failing_on_the_payload_is_a_run_error);
    Test.add_func ("/pick/output-count", test_no_output_or_several_suggest_collecting);
    Test.add_func ("/pick/reuse", test_a_program_runs_again_after_failing);
    Test.add_func ("/pick/threads", test_concurrent_jobs_get_their_own_state);
    Test.add_func ("/pick/main-loop", test_a_large_payload_does_not_stall_the_main_loop);
    var status = Test.run ();
    Pick.release ();
    return status;
}
