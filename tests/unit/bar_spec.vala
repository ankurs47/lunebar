// BarSpec's decisions that need no display: the bar window's CSS classes.
using Lunebar;
using Lunebar.Testing;

void test_classes_default () {
    assert_cmpstrv (spec ("main").css_classes (), { "bar", "main" });
}

void test_classes_own_after_name () {
    var s = spec ("main");
    s.classes = { "dark", "blur" };
    assert_cmpstrv (s.css_classes (), { "bar", "main", "dark", "blur" });
}

void test_classes_no_duplicates () {
    var s = spec ("main");
    s.classes = { "bar", "dark", "main", "dark" };
    assert_cmpstrv (s.css_classes (), { "bar", "main", "dark" });
}

int main (string[] args) {
    Test.init (ref args);
    Test.add_func ("/bar-spec/classes-default", test_classes_default);
    Test.add_func ("/bar-spec/classes-own-after-name", test_classes_own_after_name);
    Test.add_func ("/bar-spec/classes-no-duplicates", test_classes_no_duplicates);
    return Test.run ();
}
