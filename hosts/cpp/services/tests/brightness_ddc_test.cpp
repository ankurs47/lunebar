#include "lunebar/services/brightness/ddc.hpp"
#include "lunebar/testing/fake_process_executor.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar;
using namespace lunebar::services::brightness;

namespace {

constexpr auto kDetect = R"(Display 1
   I2C bus:  /dev/i2c-6
   DRM connector:           card1-DP-2
   Monitor:                 DEL:DELL U2723QE:ABC123
Invalid display
   I2C bus:  /dev/i2c-7
   DRM connector:           card1-HDMI-A-1
   Monitor:                 GSM:LG TV:
Display 2
   I2C bus:  /dev/i2c-9
   DRM_connector:           card0-HDMI-A-2
   Monitor:                 GSM:LG ULTRAFINE:
)";

} // namespace

TEST_CASE("detect lists valid displays with bus, model and connector", "[services][brightness]") {
    const auto monitors = parse_detect(kDetect);
    REQUIRE(monitors.size() == 2);
    CHECK(monitors[0] == Monitor{.bus = 6, .model = "DELL U2723QE", .output = "DP-2"});
    CHECK(monitors[1] == Monitor{.bus = 9, .model = "LG ULTRAFINE", .output = "HDMI-A-2"});
    CHECK(parse_detect("No displays found.\n").empty());
}

TEST_CASE("calls on a detected bus skip the DDC checks", "[services][brightness]") {
    CHECK(on_bus(6, {"getvcp", "10", "--brief"}) ==
          std::vector<std::string>{"--bus", "6", "--skip-ddc-checks", "getvcp", "10", "--brief"});
}

TEST_CASE("getvcp brief gives the current level and the range", "[services][brightness]") {
    CHECK(parse_vcp("VCP 10 C 50 100\n") == std::pair<std::uint32_t, std::uint32_t>(50, 100));
    CHECK_FALSE(parse_vcp("VCP 10 ERR\n"));
    CHECK_FALSE(parse_vcp("VCP 10 C 5 0"));
}

TEST_CASE("ddcutil is run for each call and its failures are explained", "[services][brightness]") {
    testing::FakeScheduler scheduler;
    testing::FakeProcessExecutor executor(scheduler);
    executor.on_run([](const core::ProcessSpec& spec) {
        testing::FakeProcessExecutor::RunPlan plan;
        if (spec.argv.back() == "--terse") {
            plan.output.stdout_text = kDetect;
        } else if (spec.argv.back() == "--brief") {
            plan.output = {.exit_code = 1, .stdout_text = "", .stderr_text = " no such bus\n"};
        }
        return plan;
    });
    const Ddc ddc(executor);
    core::TaskScope scope;
    std::size_t found = 0;
    std::string refusal;
    bool done = false;
    scope.spawn(
        [](const Ddc& reader, std::size_t& count, std::string& reason,
           bool& finished) -> core::Task<void> {
            count = (co_await reader.detect({})).size();
            try {
                (void)co_await reader.read(6, {});
            } catch (const core::Error& error) {
                reason = error.what();
            }
            finished = true;
        },
        std::cref(ddc), std::ref(found), std::ref(refusal), std::ref(done));
    scheduler.run_until_idle();
    CHECK(done);
    CHECK(found == 2);
    CHECK(refusal == "no such bus");
    REQUIRE(executor.recorded_specs().size() == 2);
    CHECK(executor.recorded_specs()[0].argv ==
          std::vector<std::string>{"ddcutil", "detect", "--terse"});
}

TEST_CASE("a timed-out call names its subcommand, not the bus option", "[services][brightness]") {
    testing::FakeScheduler scheduler;
    testing::FakeProcessExecutor executor(scheduler);
    executor.on_run([](const core::ProcessSpec&) {
        testing::FakeProcessExecutor::RunPlan plan;
        plan.delay = std::chrono::hours(1);
        return plan;
    });
    const Ddc ddc(executor);
    core::TaskScope scope;
    std::string refusal;
    scope.spawn(
        [](const Ddc& each, std::string& out) -> core::Task<void> {
            try {
                (void)co_await each.read(6, {});
            } catch (const core::Error& error) {
                out = error.what();
            }
        },
        std::cref(ddc), std::ref(refusal));
    scheduler.advance(std::chrono::minutes(2));
    CHECK(refusal == "ddcutil getvcp timed out");
}
