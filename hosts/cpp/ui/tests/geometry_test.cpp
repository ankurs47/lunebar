#include "lunebar/ui/widgets.hpp"

#include <glibmm/main.h>
#include <gtkmm/label.h>
#include <gtkmm/window.h>

#include <catch2/catch_test_macros.hpp>

using namespace lunebar;

TEST_CASE("a widget that is not mapped has no geometry", "[ui][geometry]") {
    const auto label = ui::make_widget("label");
    CHECK(ui::geometry(*label).is_null());
}

TEST_CASE("a mapped widget is placed in its window", "[ui][geometry]") {
    Gtk::Window window;
    const auto label = ui::make_widget("label");
    dynamic_cast<Gtk::Label&>(*label).set_text("geometry");
    window.set_default_size(200, 50);
    window.set_child(*label);
    window.present();
    // Mapped first, sized by the first layout after it.
    for (int turn = 0; turn < 50 && label->get_width() == 0; ++turn) {
        Glib::MainContext::get_default()->iteration(true);
    }
    REQUIRE(label->get_mapped());
    const auto geometry = ui::geometry(*label);
    CHECK(*geometry.get("window_width").as_i64() == 200);
    CHECK(*geometry.get("window_height").as_i64() == 50);
    CHECK(*geometry.get("x").as_f64() == 0.0);
    CHECK(*geometry.get("width").as_f64() > 0.0);
    window.unset_child();
    window.destroy();
}
