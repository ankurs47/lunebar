#include "lunebar/contract/host_error.hpp"
#include "lunebar/ui/property_binder.hpp"
#include "lunebar/ui/widgets.hpp"

#include <gtk/gtk.h>
#include <gtkmm/entry.h>
#include <gtkmm/label.h>
#include <gtkmm/window.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <memory>

using namespace lunebar;
using Catch::Matchers::ContainsSubstring;
using contract::HostError;
using contract::Value;

namespace {

// A widget as JS gets one: made with the C constructor (a gtkmm one would change the type name the
// error messages quote), with the one reference here on its gtkmm wrapper.
struct WidgetRef {
    explicit WidgetRef(GtkWidget* created)
        : owned(Glib::make_refptr_for_instance(&ui::wrapped(g_object_ref_sink(created)))),
          widget(created) {}

    Glib::RefPtr<Gtk::Widget> owned;
    GtkWidget* widget;
    [[nodiscard]] GObject* object() const { return G_OBJECT(widget); }
    template <typename T> [[nodiscard]] T& as() const { return dynamic_cast<T&>(*owned); }
};

ui::PropertyBinder binder(GtkWidget* known = nullptr) {
    return ui::PropertyBinder([known](std::uint32_t id) -> GtkWidget* {
        if (id != 7 || known == nullptr) {
            throw HostError::invalid("no widget " + std::to_string(id));
        }
        return known;
    });
}

} // namespace

TEST_CASE("properties round-trip as plain values", "[ui][properties]") {
    const WidgetRef label(gtk_label_new(nullptr));
    const auto props = binder();

    props.set(label.object(), "label", Value("hello"));
    CHECK(props.get(label.object(), "label") == Value("hello"));
    props.set(label.object(), "xalign", Value(0.25));
    CHECK(props.get(label.object(), "xalign") == Value(0.25));
    props.set(label.object(), "lines", Value(3));
    CHECK(props.get(label.object(), "lines") == Value(3));
    props.set(label.object(), "wrap", Value(true));
    CHECK(props.get(label.object(), "wrap") == Value(true));
    props.set(label.object(), "ellipsize", Value("end"));
    CHECK(props.get(label.object(), "ellipsize") == Value("end"));
    props.set(label.object(), "tooltip_text", Value());
    CHECK(props.get(label.object(), "tooltip_text").is_null());
}

TEST_CASE("an enum goes by nick, with dashes written as underscores", "[ui][properties]") {
    const WidgetRef label(gtk_label_new(nullptr));
    const auto props = binder();

    props.set(label.object(), "wrap_mode", Value("word_char"));
    CHECK(props.get(label.object(), "wrap_mode") == Value("word_char"));
    CHECK_THROWS_WITH(props.set(label.object(), "wrap_mode", Value("sideways")),
                      ContainsSubstring("one of 'word', 'char', 'word_char'"));
}

TEST_CASE("a wrong value is a TypeError naming the property", "[ui][properties]") {
    const WidgetRef label(gtk_label_new(nullptr));
    const auto props = binder();

    CHECK_THROWS_WITH(props.set(label.object(), "label", Value(5)),
                      "GtkLabel.label: expected a string, got a number");
    CHECK_THROWS_WITH(props.set(label.object(), "wrap", Value("yes")),
                      ContainsSubstring("expected true or false"));
    CHECK_THROWS_WITH(props.set(label.object(), "lines", Value(1.5)),
                      ContainsSubstring("expected a whole number"));
    CHECK_THROWS_WITH(props.set(label.object(), "lines", Value(std::int64_t{1} << 40)),
                      ContainsSubstring("expected a whole number"));
    CHECK_THROWS_WITH(props.set(label.object(), "xalign", Value(9.0)),
                      "GtkLabel.xalign: out of range");
    CHECK_THROWS_WITH(props.set(label.object(), "nope", Value(1)),
                      "GtkLabel has no property 'nope'");
    CHECK_THROWS_WITH(props.set(label.object(), "mnemonic_keyval", Value(1)),
                      "GtkLabel.mnemonic_keyval can't be set");
    CHECK_THROWS_AS(props.set(label.object(), "label", Value(5)), HostError);
}

TEST_CASE("a dotted name reaches into an object property", "[ui][properties]") {
    const WidgetRef scale(gtk_scale_new(GTK_ORIENTATION_HORIZONTAL, nullptr));
    const auto props = binder();

    props.set(scale.object(), "adjustment.upper", Value(50.0));
    props.set(scale.object(), "adjustment.value", Value(12.5));
    CHECK(props.get(scale.object(), "adjustment.value") == Value(12.5));
    CHECK_THROWS_WITH(props.get(scale.object(), "digits.value"), "GtkScale.digits holds no object");
}

TEST_CASE("a widget property takes a handle, and a missing one is an error", "[ui][properties]") {
    const WidgetRef label(gtk_label_new(nullptr));
    const WidgetRef target(gtk_entry_new());
    const auto props = binder(target.widget);

    props.set(label.object(), "mnemonic_widget", Value(7));
    CHECK(label.as<Gtk::Label>().get_mnemonic_widget() == &target.as<Gtk::Entry>());
    props.set(label.object(), "mnemonic_widget", Value());
    CHECK(label.as<Gtk::Label>().get_mnemonic_widget() == nullptr);
    CHECK_THROWS_WITH(props.set(label.object(), "mnemonic_widget", Value(8)), "no widget 8");
    CHECK_THROWS_WITH(props.set(label.object(), "mnemonic_widget", Value("x")),
                      ContainsSubstring("expected a widget"));
}

TEST_CASE("a file property takes a path or a URI and reads as a URI", "[ui][properties]") {
    const WidgetRef picture(gtk_picture_new());
    const auto props = binder();

    props.set(picture.object(), "file", Value("/tmp/a.png"));
    CHECK(props.get(picture.object(), "file") == Value("file:///tmp/a.png"));
    props.set(picture.object(), "file", Value("file:///tmp/b.png"));
    CHECK(props.get(picture.object(), "file") == Value("file:///tmp/b.png"));
}

TEST_CASE("a file property is cleared with null", "[ui][properties]") {
    const WidgetRef picture(gtk_picture_new());
    const auto props = binder();

    props.set(picture.object(), "file", Value("/tmp/a.png"));
    props.set(picture.object(), "file", Value());
    CHECK(props.get(picture.object(), "file").is_null());
}

TEST_CASE("a file URI without slashes is a URI, not a relative path", "[ui][properties]") {
    const WidgetRef picture(gtk_picture_new());
    const auto props = binder();

    props.set(picture.object(), "file", Value("file:/tmp/a.png"));
    CHECK(props.get(picture.object(), "file") == Value("file:///tmp/a.png"));
}

TEST_CASE("a NUL in a name or a string is refused, not cut short", "[ui][properties]") {
    const WidgetRef label(gtk_label_new("keep"));
    const auto props = binder();
    const std::string nul("a\0b", 3);

    CHECK_THROWS_AS(props.set(label.object(), std::string_view("label\0x", 7), Value("x")),
                    HostError);
    CHECK_THROWS_AS(props.get(label.object(), std::string_view("label\0x", 7)), HostError);
    CHECK_THROWS_AS(props.set(label.object(), "label", Value(nul)), HostError);
    CHECK_THROWS_AS(props.set(label.object(), "ellipsize", Value(std::string("end\0x", 5))),
                    HostError);
    CHECK(props.get(label.object(), "label") == Value("keep"));
    const WidgetRef picture(gtk_picture_new());
    CHECK_THROWS_AS(props.set(picture.object(), "file", Value(nul)), HostError);
}

TEST_CASE("a float that rounds into range is still out of it", "[ui][properties]") {
    const WidgetRef label(gtk_label_new(nullptr));
    const auto props = binder();

    CHECK_THROWS_WITH(props.set(label.object(), "xalign", Value(1.0000000298023224)),
                      "GtkLabel.xalign: out of range");
    CHECK_NOTHROW(props.set(label.object(), "xalign", Value(1.0)));
}

TEST_CASE("a widget handle of the wrong kind is refused", "[ui][properties]") {
    const WidgetRef label(gtk_label_new(nullptr));
    const WidgetRef other(gtk_label_new(nullptr));
    const WidgetRef window_owner(gtk_window_new());
    const auto props = binder(other.widget);

    CHECK_THROWS_WITH(props.set(window_owner.object(), "transient_for", Value(7)),
                      ContainsSubstring("expected a GtkWindow"));
    CHECK(window_owner.as<Gtk::Window>().get_transient_for() == nullptr);
}

TEST_CASE("a popover shows only on a shown widget", "[ui][properties]") {
    const WidgetRef popover(gtk_popover_new());
    const auto props = binder();

    CHECK_THROWS_WITH(props.set(popover.object(), "visible", Value(true)),
                      "a popover shows only on a shown widget");
    CHECK_NOTHROW(props.set(popover.object(), "visible", Value(false)));
}
