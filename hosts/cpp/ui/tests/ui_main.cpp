#include <gtk/gtk.h>
#include <gtkmm/init.h>

#include <catch2/catch_session.hpp>

#include <cstdlib>
#include <print>

// Meson reads 77 as "skipped". Widgets need a display, and never the live one: `tools/bench/run.sh`
// starts a headless Sway and sets LUNEBAR_HEADLESS.
int main(int argc, char** argv) {
    if (std::getenv("LUNEBAR_HEADLESS") == nullptr) {
        std::println("ui tests skipped: run them under tools/bench/run.sh (a headless display)");
        return 77;
    }
    // The runner opted in, so a display that will not open is a failure, not a skip.
    if (gtk_init_check() == 0) {
        std::println("ui tests failed: LUNEBAR_HEADLESS is set but GTK cannot open a display");
        return 1;
    }
    // gtk_init_check opened the display; gtkmm still has to learn its wrapper types.
    Gtk::init_gtkmm_internals();
    return Catch::Session().run(argc, argv);
}
