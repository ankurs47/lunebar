#include "lunebar/services/brightness/backlight.hpp"
#include "lunebar/testing/temp_dir.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar;
using namespace lunebar::services::brightness;

TEST_CASE("backlights are read with their connector", "[services][brightness]") {
    const testing::TempDir sys;
    sys.write("class/backlight/intel_backlight/brightness", "9600\n");
    sys.write("class/backlight/intel_backlight/max_brightness", "19200\n");
    sys.link("class/backlight/intel_backlight/device", "devices/card1-eDP-1");
    const auto all = read_backlights(sys.path());
    REQUIRE(all.size() == 1);
    const auto display = all[0].display();
    CHECK(display.id == "backlight:intel_backlight");
    CHECK(display.level == 50);
    CHECK(display.output == "eDP-1");
}

TEST_CASE("without a connector the connected panel is taken", "[services][brightness]") {
    const testing::TempDir sys;
    sys.write("class/backlight/amdgpu_bl0/brightness", "255");
    sys.write("class/backlight/amdgpu_bl0/max_brightness", "255");
    sys.write("class/drm/card0-DP-1/status", "connected\n");
    sys.write("class/drm/card0-eDP-1/status", "connected\n");
    const auto all = read_backlights(sys.path());
    REQUIRE(all.size() == 1);
    CHECK(all[0].output == "eDP-1");
    CHECK(all[0].display().level == 100);
}

TEST_CASE("unreadable or zero-range backlights are left out", "[services][brightness]") {
    const testing::TempDir sys;
    sys.write("class/backlight/broken/max_brightness", "0");
    sys.write("class/backlight/broken/brightness", "0");
    sys.write("class/backlight/garbled/max_brightness", "100");
    sys.write("class/backlight/garbled/brightness", "bright");
    CHECK(read_backlights(sys.path()).empty());
    CHECK(read_backlights(sys.path() / "missing").empty());
}

TEST_CASE("levels convert both ways", "[services][brightness]") {
    CHECK(percent_of(1, 3) == 33);
    CHECK(percent_of(0, 0) == 0);
    CHECK(raw_of(50, 19200) == 9600);
    CHECK(raw_of(150, 255) == 255);
    CHECK(connector_name("card12-HDMI-A-1") == "HDMI-A-1");
    CHECK_FALSE(connector_name("renderD128"));
}
