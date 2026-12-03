using Lunebar;
using Lunebar.Testing;

Output desk () {
    return new Output ("DP-3", "Dell Inc.", "DELL U2723QE", "Dell Inc. DELL U2723QE 5KC0KK3 (DP-3)");
}

Output laptop () {
    return new Output ("eDP-1", "BOE", "0x0BCA", "BOE 0x0BCA (eDP-1)");
}

void test_glob () {
    assert_true (OutputMatch.all ().matches (desk ()));
    assert_true (OutputMatch.all ().matches (new Output ("")));
    assert_true (new GlobMatch ("DP-*").matches (desk ()));
    assert_false (new GlobMatch ("DP-*").matches (laptop ()));
    assert_true (new GlobMatch ("eDP-1").matches (laptop ()));
    // The whole name, not a prefix or substring.
    assert_false (new GlobMatch ("eDP").matches (laptop ()));
    assert_false (new GlobMatch ("DP-3").matches (new Output ("eDP-3")));
}

void test_fields () throws Error {
    var m = new FieldsMatch ();
    m.add_regex (OutputField.MODEL, new Regex ("U2723QE"));
    assert_true (m.matches (desk ()));
    assert_false (m.matches (laptop ()));

    // Every field given must match.
    m.add_exact (OutputField.MAKE, "Dell Inc.");
    assert_true (m.matches (desk ()));
    m.add_exact (OutputField.CONNECTOR, "DP-1");
    assert_false (m.matches (desk ()));
}

void test_exact_is_whole_string () {
    var m = new FieldsMatch ();
    m.add_exact (OutputField.MAKE, "Dell");
    assert_false (m.matches (desk ()));
}

void test_regex_flags () throws Error {
    var m = new FieldsMatch ();
    m.add_regex (OutputField.DESCRIPTION, new Regex ("u2723qe", RegexCompileFlags.CASELESS));
    assert_true (m.matches (desk ()));
}

void test_unreported_field () throws Error {
    // An output that doesn't report a field fails any match on it but the empty string.
    var m = new FieldsMatch ();
    m.add_regex (OutputField.MODEL, new Regex ("."));
    assert_false (m.matches (new Output ("HEADLESS-1")));
}

void test_empty_fields_match_all () {
    assert_true (new FieldsMatch ().matches (desk ()));
}

void test_parse_field () throws Error {
    assert_true (OutputField.parse ("description") == OutputField.DESCRIPTION);
    try {
        OutputField.parse ("modle");
        assert_not_reached ();
    } catch (ConfigError e) {
        assert_true (e is ConfigError.INVALID);
        assert_true ("modle" in e.message);
        assert_true ("model" in e.message);
    }
}

void test_any_and_predicate () {
    var any = new AnyMatch ({ new GlobMatch ("HDMI-*"), new PredicateMatch ((o) => o.make == "BOE") });
    assert_true (any.matches (laptop ()));
    assert_false (any.matches (desk ()));
    assert_false (new AnyMatch ({}).matches (desk ()));
}

void test_to_string () {
    assert_cmpstr (desk ().to_string (), CompareOperator.EQ, "DP-3 (Dell Inc. DELL U2723QE)");
    assert_cmpstr (new Output ("HEADLESS-1").to_string (), CompareOperator.EQ, "HEADLESS-1");
    assert_cmpstr (new Output ("X-1", "", "M").to_string (), CompareOperator.EQ, "X-1 (M)");
}

int main (string[] args) {
    Test.init (ref args);
    Test.add_func ("/output-match/glob", test_glob);
    add ("/output-match/fields", test_fields);
    Test.add_func ("/output-match/exact-is-whole-string", test_exact_is_whole_string);
    add ("/output-match/regex-flags", test_regex_flags);
    add ("/output-match/unreported-field", test_unreported_field);
    Test.add_func ("/output-match/empty-fields-match-all", test_empty_fields_match_all);
    add ("/output-match/parse-field", test_parse_field);
    Test.add_func ("/output-match/any-and-predicate", test_any_and_predicate);
    Test.add_func ("/output-match/to-string", test_to_string);
    return Test.run ();
}
