#include "lunebar/services/system/reading.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar::services::system;
using namespace std::chrono_literals;
using lunebar::core::Clock;

namespace {

constexpr Units kUnits{.ticks_per_second = 100, .page = 4096};

Reading reading(Clock::time_point at, std::uint64_t busy) {
    Reading found;
    found.at = at;
    found.total = Times{.total = 1000 + (busy * 2), .idle = 500};
    found.cores = {{0, {.total = 500 + busy, .idle = 250}},
                   {2, {.total = 500 + busy, .idle = 250}}};
    found.memory = Memory{.total = 100, .available = 40};
    return found;
}

} // namespace

TEST_CASE("cpu needs two readings, then joins the history", "[services][system]") {
    const auto start = Clock::now();
    Snapshot snapshot;
    const auto first = reading(start, 0);
    update(snapshot, nullptr, first, kUnits);
    CHECK(snapshot.available);
    CHECK_FALSE(snapshot.cpu);
    CHECK(snapshot.cpu_history.empty());
    CHECK(snapshot.threads == 2);
    update(snapshot, &first, reading(start, 100), kUnits);
    CHECK(snapshot.cpu == 100.0);
    CHECK(snapshot.cpu_history == std::vector<double>{100.0});
}

TEST_CASE("a tick without a rate keeps the last cpu", "[services][system]") {
    Snapshot snapshot;
    snapshot.cpu = 40.0;
    update(snapshot, nullptr, reading(Clock::now(), 0), kUnits);
    CHECK(snapshot.cpu == 40.0);
    CHECK(snapshot.cpu_history.empty()); // kept, not added again
}

TEST_CASE("the history keeps the last sixty", "[services][system]") {
    const auto start = Clock::now();
    Snapshot snapshot;
    for (std::uint64_t i = 0; i < 70; ++i) {
        const auto before = reading(start, i);
        update(snapshot, &before, reading(start, i + 1), kUnits);
    }
    CHECK(snapshot.cpu_history.size() == kHistory);
}

TEST_CASE("cores are numbered and compared number to number", "[services][system]") {
    const auto start = Clock::now();
    auto now = reading(start, 50);
    now.frequencies = {3.0e9, std::nullopt};
    Snapshot snapshot;
    const auto before = reading(start, 0);
    update(snapshot, &before, now, kUnits);
    REQUIRE(snapshot.cores.size() == 2);
    CHECK(snapshot.cores[0].id == "cpu0");
    CHECK(snapshot.cores[1].id == "cpu2");
    CHECK(snapshot.cores[0].usage == 100.0);
    CHECK(snapshot.cores[0].frequency == 3.0e9);
    CHECK_FALSE(snapshot.cores[1].frequency);
    CHECK(snapshot.cpu_frequency == 3.0e9); // the average of those known
}

TEST_CASE("what a tick skips keeps its last value", "[services][system]") {
    Snapshot snapshot;
    snapshot.cores = {Core{}};
    snapshot.disks = {Disk{}};
    Reading gone;
    gone.at = Clock::now();
    gone.uptime = 5.0;
    update(snapshot, nullptr, gone, kUnits);
    CHECK_FALSE(snapshot.available); // no /proc/stat
    CHECK(snapshot.cores.size() == 1);
    CHECK(snapshot.disks.size() == 1);
    CHECK(snapshot.uptime == 5.0);
}

TEST_CASE("processes need a scan before", "[services][system]") {
    const auto start = Clock::now();
    const auto scan = [](std::uint64_t ticks) {
        return Scan{{1, Sample{.name = "a", .ticks = ticks, .pages = 1}}};
    };
    auto before = reading(start, 0);
    before.processes = scan(0);
    auto now = reading(start + 2s, 0);
    now.processes = scan(100);
    Snapshot snapshot;
    update(snapshot, nullptr, before, kUnits);
    CHECK(snapshot.processes.empty()); // one scan
    update(snapshot, &before, now, kUnits);
    REQUIRE(snapshot.processes.size() == 1);
    CHECK(snapshot.processes[0].cpu == 50.0);
    CHECK(snapshot.processes[0].memory == 4096);
}

TEST_CASE("a real reading finds the totals and what was asked", "[services][system]") {
    const auto found = read({.cores = true, .disks = true, .processes = true, .model = false});
    REQUIRE(found.total);
    CHECK_FALSE(found.cores.empty());
    CHECK(found.frequencies.size() == found.cores.size());
    CHECK(found.memory);
    CHECK(found.load);
    CHECK(found.uptime);
    CHECK_FALSE(found.model);
    REQUIRE(found.disks);
    REQUIRE(found.processes);
    CHECK_FALSE(found.processes->empty());
    const auto minimal = read({});
    CHECK_FALSE(minimal.disks);
    CHECK_FALSE(minimal.processes);
    CHECK(minimal.frequencies.empty());
}
