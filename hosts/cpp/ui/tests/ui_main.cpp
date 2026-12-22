#include <gtk/gtk.h>

#include <catch2/catch_session.hpp>

#include <cstdio>
#include <cstdlib>

// Meson reads 77 as "skipped". Widgets need a display, and never the live one: `tools/bench/run.sh`
// starts a headless Sway and sets LUNEBAR_HEADLESS.
int main(int argc, char** argv) {
    if (std::getenv("LUNEBAR_HEADLESS") == nullptr || !gtk_init_check()) {
        std::puts("ui tests skipped: run them under tools/bench/run.sh (a headless display)");
        return 77;
    }
    return Catch::Session().run(argc, argv);
}
