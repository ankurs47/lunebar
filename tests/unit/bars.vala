// Bars against fake outputs and fake bars: which bars exist as outputs come and go.
using Lunebar;
using Lunebar.Testing;

string[] names (BarHandle[] bars) {
    string[] n = {};
    foreach (unowned var b in bars) n += ((FakeBar) b).spec.name;
    return n;
}

void test_one_bar_per_matching_output () {
    var outputs = new FakeOutputs ();
    var a = outputs.plug ("DP-1");
    var b = outputs.plug ("eDP-1");
    var factory = new FakeBarFactory ();
    var bars = new Bars (outputs.model, factory, { spec ("main"), spec ("dock", "DP-*") });

    assert_cmpstrv (names (bars.on (a)), { "main", "dock" });
    assert_cmpstrv (names (bars.on (b)), { "main" });
    assert_cmpuint (bars.length, CompareOperator.EQ, 3);
    assert_cmpuint (factory.made.length, CompareOperator.EQ, 3);
}

void test_hotplug_adds_and_removes () {
    var outputs = new FakeOutputs ({ "DP-1" });
    var factory = new FakeBarFactory ();
    var bars = new Bars (outputs.model, factory, { spec ("main") });

    var b = outputs.plug ("DP-2");
    assert_cmpstrv (names (bars.on (b)), { "main" });
    assert_cmpuint (factory.live (), CompareOperator.EQ, 2);

    var on_b = (FakeBar) bars.on (b)[0];
    outputs.unplug ("DP-2");
    assert_true (on_b.discarded);
    assert_cmpuint (bars.on (b).length, CompareOperator.EQ, 0);
    assert_cmpuint (factory.live (), CompareOperator.EQ, 1);
}

void test_replug_builds_a_new_bar () {
    var outputs = new FakeOutputs ({ "DP-1" });
    var factory = new FakeBarFactory ();
    var bars = new Bars (outputs.model, factory, { spec ("main", "DP-1") });

    outputs.unplug ("DP-1");
    assert_cmpuint (bars.length, CompareOperator.EQ, 0);

    // A replugged monitor is a new Output with the same fields: it matches again.
    var again = outputs.plug ("DP-1");
    assert_cmpstrv (names (bars.on (again)), { "main" });
    assert_cmpuint (factory.made.length, CompareOperator.EQ, 2);
    assert_cmpuint (factory.live (), CompareOperator.EQ, 1);
}

void test_unrelated_changes_keep_bars () {
    var outputs = new FakeOutputs ();
    var a = outputs.plug ("DP-1");
    var bars = new Bars (outputs.model, new FakeBarFactory (), { spec ("main") });
    var first = (FakeBar) bars.on (a)[0];

    // Other outputs coming and going, before and after this one, never rebuild its bar.
    outputs.plug_at (0, "HDMI-A-1");
    outputs.plug ("DP-2");
    outputs.unplug ("HDMI-A-1");
    outputs.unplug ("DP-2");
    assert_true (bars.on (a)[0] == first);
    assert_false (first.discarded);
}

void test_all_outputs_gone () {
    var outputs = new FakeOutputs ({ "DP-1", "DP-2" });
    var factory = new FakeBarFactory ();
    var bars = new Bars (outputs.model, factory, { spec ("main") });

    outputs.unplug_all ();
    assert_cmpuint (bars.length, CompareOperator.EQ, 0);
    assert_cmpuint (factory.live (), CompareOperator.EQ, 0);

    var c = outputs.plug ("DP-3");
    assert_cmpstrv (names (bars.on (c)), { "main" });
}

void test_discard_all_takes_every_bar_down_for_good () {
    var outputs = new FakeOutputs ({ "DP-1", "DP-2" });
    var factory = new FakeBarFactory ();
    var bars = new Bars (outputs.model, factory, { spec ("top"), spec ("low") });
    assert_cmpuint (factory.live (), CompareOperator.EQ, 4);

    bars.discard_all ();
    assert_cmpuint (bars.length, CompareOperator.EQ, 0);
    assert_cmpuint (factory.live (), CompareOperator.EQ, 0);
    outputs.plug ("DP-3");
    assert_cmpuint (bars.length, CompareOperator.EQ, 0);
}

void test_closed_bar_is_rebuilt_while_output_stays () {
    var outputs = new FakeOutputs ();
    var a = outputs.plug ("DP-1");
    var bars = new Bars (outputs.model, new FakeBarFactory (), { spec ("main") });

    var first = (FakeBar) bars.on (a)[0];
    first.closed ();
    assert_true (first.discarded);
    // Not rebuilt in the same callback: the output may be on its way out.
    assert_cmpuint (bars.length, CompareOperator.EQ, 0);

    flush ();
    var second = bars.on (a);
    assert_cmpstrv (names (second), { "main" });
    assert_true (second[0] != first);
}

void test_closed_bar_then_output_removed () {
    var outputs = new FakeOutputs ({ "DP-1" });
    var factory = new FakeBarFactory ();
    var bars = new Bars (outputs.model, factory, { spec ("main") });

    // The compositor closes the surface just before the output leaves the list.
    factory.made[0].closed ();
    outputs.unplug ("DP-1");
    flush ();
    assert_cmpuint (bars.length, CompareOperator.EQ, 0);
    assert_cmpuint (factory.made.length, CompareOperator.EQ, 1);
}

void test_closed_twice_is_harmless () {
    var outputs = new FakeOutputs ({ "DP-1" });
    var factory = new FakeBarFactory ();
    var bars = new Bars (outputs.model, factory, { spec ("main") });

    // FakeBar.discard asserts it runs once.
    factory.made[0].closed ();
    factory.made[0].closed ();
    flush ();
    assert_cmpuint (bars.length, CompareOperator.EQ, 1);
}

void test_warns_once_when_nothing_matches () {
    var outputs = new FakeOutputs ();
    outputs.plug ("eDP-1", "BOE", "0x0BCA");

    capture.clear ();
    var bars = new Bars (outputs.model, new FakeBarFactory (), { spec ("main", "DP-*") });
    assert_cmpuint (capture.count (LogLevelFlags.LEVEL_WARNING, "no bar matches*eDP-1 (BOE 0x0BCA)*"), EQ, 1);

    // Later outputs that still match nothing don't warn again.
    outputs.plug ("HDMI-A-1");
    assert_cmpuint (bars.length, CompareOperator.EQ, 0);
    assert_cmpuint (capture.count (LogLevelFlags.LEVEL_WARNING, "*"), EQ, 1);
}

void test_no_outputs_no_warning () {
    capture.clear ();
    var bars = new Bars (new FakeOutputs ().model, new FakeBarFactory (), { spec ("main") });
    assert_cmpuint (bars.length, CompareOperator.EQ, 0);
    assert_cmpuint (capture.count (LogLevelFlags.LEVEL_WARNING, "*"), EQ, 0);
}

void test_bars_freed_with_manager () {
    var outputs = new FakeOutputs ({ "DP-1" });
    var factory = new FakeBarFactory ();
    var bars = new Bars (outputs.model, factory, { spec ("main") });
    var first = factory.made[0];
    factory.made[0].closed ();
    var weak = WeakRef (bars);
    bars = null;
    // Neither its bars' handlers nor its pending rebuild keep the manager alive.
    assert_null (weak.get ());
    // The rebuild is cancelled with it; nothing runs on a freed object.
    flush ();
    assert_cmpuint (factory.made.length, CompareOperator.EQ, 1);
    assert_true (first.discarded);
}

void test_freed_with_live_bars () {
    var outputs = new FakeOutputs ({ "DP-1", "DP-2" });
    var bars = new Bars (outputs.model, new FakeBarFactory (), { spec ("main") });
    var weak = WeakRef (bars);
    bars = null;
    assert_null (weak.get ());
    // Its outputs handler went with it.
    outputs.plug ("DP-3");
}

LogCapture capture;

int main (string[] args) {
    Test.init (ref args);
    capture = new LogCapture ();
    Test.add_func ("/bars/one-bar-per-matching-output", test_one_bar_per_matching_output);
    Test.add_func ("/bars/hotplug-adds-and-removes", test_hotplug_adds_and_removes);
    Test.add_func ("/bars/replug-builds-a-new-bar", test_replug_builds_a_new_bar);
    Test.add_func ("/bars/unrelated-changes-keep-bars", test_unrelated_changes_keep_bars);
    Test.add_func ("/bars/all-outputs-gone", test_all_outputs_gone);
    Test.add_func ("/bars/closed-bar-rebuilt", test_closed_bar_is_rebuilt_while_output_stays);
    Test.add_func ("/bars/closed-bar-then-output-removed", test_closed_bar_then_output_removed);
    Test.add_func ("/bars/closed-twice", test_closed_twice_is_harmless);
    Test.add_func ("/bars/warns-once-when-nothing-matches", test_warns_once_when_nothing_matches);
    Test.add_func ("/bars/no-outputs-no-warning", test_no_outputs_no_warning);
    Test.add_func ("/bars/freed-with-pending-rebuild", test_bars_freed_with_manager);
    Test.add_func ("/bars/freed-with-live-bars", test_freed_with_live_bars);
    Test.add_func ("/bars/discard-all", test_discard_all_takes_every_bar_down_for_good);
    return Test.run ();
}
