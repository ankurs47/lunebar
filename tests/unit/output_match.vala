using Lunebar;

Output desk () {
    return new Output ("DP-3", "Dell Inc.", "DELL U2723QE", "Dell Inc. DELL U2723QE 5KC0KK3 (DP-3)");
}

Output laptop () {
    return new Output ("eDP-1", "BOE", "0x0BCA", "BOE 0x0BCA (eDP-1)");
}

void test_glob () {
    assert_true (OutputMatch.all ().matches (desk ()));
    assert_true (new GlobMatch ("DP-*").matches (desk ()));
    assert_false (new GlobMatch ("DP-*").matches (laptop ()));
    assert_true (new GlobMatch ("eDP-1").matches (laptop ()));
    assert_false (new GlobMatch ("eDP").matches (laptop ()));
}

void test_fields () throws Error {
    var m = new FieldsMatch ();
    m.regex ("model", new Regex ("U2723QE"));
    assert_true (m.matches (desk ()));
    assert_false (m.matches (laptop ()));

    m.exact ("make", "Dell Inc.");
    assert_true (m.matches (desk ()));
    m.exact ("connector", "DP-1");
    assert_false (m.matches (desk ()));

    // Exact means the whole string.
    var partial = new FieldsMatch ();
    partial.exact ("make", "Dell");
    assert_false (partial.matches (desk ()));

    // An output that doesn't report a field fails a match on it.
    var unknown = new FieldsMatch ();
    unknown.regex ("model", new Regex ("."));
    assert_false (unknown.matches (new Output ("HEADLESS-1")));
}

void test_unknown_field () {
    try {
        new FieldsMatch ().exact ("modle", "x");
        assert_not_reached ();
    } catch (Error e) {
        assert_true ("modle" in e.message);
    }
}

void test_any_and_predicate () {
    var any = new AnyMatch ({ new GlobMatch ("HDMI-*"), new PredicateMatch ((o) => o.make == "BOE") });
    assert_true (any.matches (laptop ()));
    assert_false (any.matches (desk ()));
    assert_false (new AnyMatch ({}).matches (desk ()));
}

int main (string[] args) {
    Test.init (ref args);
    Test.add_func ("/output-match/glob", test_glob);
    Test.add_func ("/output-match/fields", () => {
        try {
            test_fields ();
        } catch (Error e) {
            error (e.message);
        }
    });
    Test.add_func ("/output-match/unknown-field", test_unknown_field);
    Test.add_func ("/output-match/any-and-predicate", test_any_and_predicate);
    return Test.run ();
}
