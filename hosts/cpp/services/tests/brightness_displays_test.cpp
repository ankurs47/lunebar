#include "lunebar/services/brightness/displays.hpp"
#include "lunebar/testing/fake_process_executor.hpp"
#include "lunebar/testing/fake_scheduler.hpp"
#include "lunebar/testing/temp_dir.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar;
using namespace lunebar::services::brightness;
using namespace std::chrono_literals;

namespace {

constexpr auto kDetect = R"(Display 1
   I2C bus:  /dev/i2c-6
   DRM connector:           card1-DP-2
   Monitor:                 DEL:DELL U2723QE:ABC123
Display 2
   I2C bus:  /dev/i2c-9
   Monitor:                 GSM:LG ULTRAFINE:
)";

struct Fixture {
    testing::FakeScheduler scheduler;
    testing::FakeProcessExecutor executor{scheduler};
    testing::TempDir sys;
    std::shared_ptr<Displays> displays = Displays::make(
        scheduler, platform::dbus::Bus::system(), std::make_shared<Ddc>(executor), sys.path());
    int notified = 0;
    core::TaskScope scope;

    Fixture() {
        displays->listen([this] { ++notified; });
    }

    void backlight(const std::string& raw) const {
        sys.write("class/backlight/acpi_video0/max_brightness", "10");
        sys.write("class/backlight/acpi_video0/brightness", raw);
    }

    // Monitors on buses 6 and 9, whose levels the test sets.
    void monitors(std::string six, std::string nine) {
        executor.on_run(
            [six = std::move(six), nine = std::move(nine)](const core::ProcessSpec& spec) {
                testing::FakeProcessExecutor::RunPlan plan;
                const auto has = [&](std::string_view argument) {
                    return std::ranges::find(spec.argv, argument) != spec.argv.end();
                };
                if (has("--terse")) {
                    plan.output.stdout_text = kDetect;
                } else if (has("getvcp")) {
                    plan.output.stdout_text = has("6") ? six : nine;
                }
                return plan;
            });
    }

    // How a write ended: its error text, or empty.
    std::string finish(services::Write write) {
        std::optional<std::string> outcome;
        scope.spawn(
            [](services::Write pending, std::optional<std::string>& out) -> core::Task<void> {
                try {
                    co_await std::move(pending);
                    out = "";
                } catch (const core::Error& error) {
                    out = error.what();
                }
            },
            std::move(write), std::ref(outcome));
        scheduler.run_until_idle();
        REQUIRE(outcome);
        return *outcome;
    }
};

} // namespace

TEST_CASE("backlights are followed and published without DDC", "[services][brightness]") {
    Fixture f;
    f.backlight("3");
    f.displays->use_ddc(false);
    f.displays->follow({.levels = true, .live = false});
    REQUIRE(f.displays->snapshot().displays.size() == 1);
    CHECK(f.displays->snapshot().displays[0].level == 30);
    CHECK(f.notified == 1);

    f.backlight("5");
    f.scheduler.advance(Displays::kBacklightPeriod);
    CHECK(f.displays->snapshot().displays[0].level == 50);
    f.scheduler.advance(Displays::kBacklightPeriod);
    CHECK(f.notified == 2); // an unchanged reading says nothing

    // Stopping keeps the last levels, and nothing is read after.
    f.displays->follow({});
    f.backlight("9");
    f.scheduler.advance(5s);
    CHECK(f.displays->snapshot().displays[0].level == 50);
}

TEST_CASE("monitors are found once and read, and a write is confirmed", "[services][brightness]") {
    Fixture f;
    f.monitors("VCP 10 C 50 100", "VCP 10 C 20 40");
    f.displays->follow({.levels = true, .live = false});
    f.scheduler.run_until_idle();
    const auto shown = f.displays->snapshot().displays;
    REQUIRE(shown.size() == 2);
    CHECK(shown[0].id == "ddc:6");
    CHECK(shown[0].name == "DELL U2723QE");
    CHECK(shown[0].output == "DP-2");
    CHECK(shown[0].level == 50);
    CHECK(shown[1].level == 50);
    CHECK(shown[1].name == "LG ULTRAFINE");

    CHECK(f.finish(f.displays->set_level("ddc:6", 80)).empty());
    CHECK(f.displays->snapshot().displays[0].level == 80);
    const auto& specs = f.executor.recorded_specs();
    const auto& last = specs.back().argv;
    CHECK(std::ranges::find(last, "setvcp") != last.end());
    CHECK(std::ranges::find(last, "80") != last.end());
}

TEST_CASE("a write to a display that is not there is refused", "[services][brightness]") {
    Fixture f;
    f.displays->use_ddc(false);
    CHECK(f.finish(f.displays->set_level("ddc:6", 10)) == "no DDC/CI monitor on bus 6");
    CHECK(f.finish(f.displays->set_level("backlight:x", 10)) == "no backlight x");
    CHECK(f.finish(f.displays->set_level("other", 10)) == "no display other");
}

TEST_CASE("turning DDC/CI off drops the monitors", "[services][brightness]") {
    Fixture f;
    f.monitors("VCP 10 C 50 100", "VCP 10 C 20 40");
    f.displays->follow({.levels = true, .live = false});
    f.scheduler.run_until_idle();
    REQUIRE(f.displays->snapshot().displays.size() == 2);
    f.displays->use_ddc(false);
    CHECK(f.displays->snapshot().displays.empty());
    f.displays->use_ddc(true);
    f.scheduler.run_until_idle();
    CHECK(f.displays->snapshot().displays.size() == 2);
}
