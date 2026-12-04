using Lunebar;
using Lunebar.Testing;

// The outcome of one Pool.run, filled in when the caller resumes.
class Outcome<T> {
    public bool done;
    public T? result;
    public Error? error;
    public Thread<void>? resumed_on;
}

// Starts `work` on the pool and runs the main loop until the caller resumes.
Outcome<T> run_on_pool<T> (owned PoolFunc<T> work, Cancellable? cancellable = null) {
    var outcome = new Outcome<T> ();
    Pool.run.begin<T> ((owned) work, cancellable, (_, res) => {
        try {
            outcome.result = Pool.run.end<T> (res);
        } catch (Error e) {
            outcome.error = e.copy ();
        }
        outcome.resumed_on = Thread.self<void> ();
        outcome.done = true;
    });
    wait_until (() => outcome.done);
    return outcome;
}

void test_work_runs_on_another_thread_and_resumes_on_this_one () {
    Thread<void>? ran_on = null;
    var outcome = run_on_pool<string> (() => {
        ran_on = Thread.self<void> ();
        return "done";
    });
    assert_cmpstr (outcome.result, EQ, "done");
    assert_true (ran_on != Thread.self<void> ());
    assert_true (outcome.resumed_on == Thread.self<void> ());
}

void test_errors_reach_the_caller () {
    var outcome = run_on_pool<string> (() => {
        throw new IOError.NOT_FOUND ("no such file");
    });
    assert_error (outcome.error, IOError.quark (), IOError.NOT_FOUND);
    assert_cmpstr (outcome.error.message, EQ, "no such file");
}

void test_the_main_loop_runs_while_work_does () {
    var ticks = 0;
    var id = Timeout.add (5, () => {
        ticks++;
        return Source.CONTINUE;
    });
    run_on_pool<bool> (() => {
        Thread.usleep (100000);
        return true;
    });
    Source.remove (id);
    assert_cmpint (ticks, GT, 5);
}

void test_cancelling_resumes_the_caller_at_once () {
    var cancellable = new Cancellable ();
    Timeout.add_once (10, () => cancellable.cancel ());
    var started = get_monotonic_time ();
    var outcome = run_on_pool<bool> (() => {
        Thread.usleep (500000);
        return true;
    }, cancellable);
    assert_error (outcome.error, IOError.quark (), IOError.CANCELLED);
    assert_true (get_monotonic_time () - started < 400000);
}

void test_work_already_cancelled_never_runs () {
    var cancellable = new Cancellable ();
    cancellable.cancel ();
    var ran = false;
    var outcome = run_on_pool<bool> (() => ran = true, cancellable);
    assert_error (outcome.error, IOError.quark (), IOError.CANCELLED);
    Thread.usleep (20000);
    assert_false (ran);
}

void test_action_errors_name_service_and_action () {
    var e = action_failed ("bluetooth", "pair", new IOError.TIMED_OUT ("no reply"));
    assert_true (e is ActionError.FAILED);
    assert_cmpstr (e.message, EQ, "bluetooth: pair: no reply");
    var cancelled = action_failed ("bluetooth", "pair", new IOError.CANCELLED ("cancelled"));
    assert_error (cancelled, IOError.quark (), IOError.CANCELLED);
}

int main (string[] args) {
    Test.init (ref args);
    Test.add_func ("/pool/threads", test_work_runs_on_another_thread_and_resumes_on_this_one);
    Test.add_func ("/pool/errors", test_errors_reach_the_caller);
    Test.add_func ("/pool/main-loop", test_the_main_loop_runs_while_work_does);
    Test.add_func ("/pool/cancel", test_cancelling_resumes_the_caller_at_once);
    Test.add_func ("/pool/cancelled-before", test_work_already_cancelled_never_runs);
    Test.add_func ("/errors/action", test_action_errors_name_service_and_action);
    return Test.run ();
}
