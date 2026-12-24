#include "lunebar/services/network/rates.hpp"
#include "lunebar/testing/temp_dir.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar;
using namespace lunebar::services::network;
using namespace std::chrono_literals;

namespace {

Counters at(core::Clock::time_point start, std::chrono::seconds seconds, std::uint64_t rx,
            std::uint64_t tx) {
    return {.rx = rx, .tx = tx, .at = start + seconds};
}

} // namespace

TEST_CASE("rates are bytes per second between readings", "[services][network]") {
    const auto start = core::Clock::now();
    Rates rates;
    CHECK_FALSE(rates.next("wlan", at(start, 0s, 1000, 500))); // a first reading
    const auto next = rates.next("wlan", at(start, 2s, 3000, 900));
    REQUIRE(next);
    CHECK(next->first == 1000.0);
    CHECK(next->second == 200.0);
}

TEST_CASE("a new device or a reset counter starts over", "[services][network]") {
    const auto start = core::Clock::now();
    Rates rates;
    CHECK_FALSE(rates.next("wlan", at(start, 0s, 1000, 500)));
    CHECK_FALSE(rates.next("eth", at(start, 1s, 5000, 500)));
    CHECK_FALSE(rates.next("eth", at(start, 2s, 10, 10))); // went backwards
    const auto next = rates.next("eth", at(start, 3s, 110, 20));
    REQUIRE(next);
    CHECK(next->first == 100.0);
    CHECK(next->second == 10.0);
    rates.reset();
    CHECK_FALSE(rates.next("eth", at(start, 4s, 210, 30)));
}

TEST_CASE("the counters are read from sysfs", "[services][network]") {
    const testing::TempDir sys;
    sys.write("wlan0/statistics/rx_bytes", "1234\n");
    sys.write("wlan0/statistics/tx_bytes", "56\n");
    sys.write("virt0/statistics/rx_bytes", "1\n");
    sys.write("odd0/statistics/rx_bytes", "x\n");
    sys.write("odd0/statistics/tx_bytes", "2\n");
    const auto counters = read_counters("wlan0", sys.path());
    REQUIRE(counters);
    CHECK(counters->rx == 1234);
    CHECK(counters->tx == 56);
    CHECK_FALSE(read_counters("gone", sys.path()));
    CHECK_FALSE(read_counters("virt0", sys.path())); // one counter missing
    CHECK_FALSE(read_counters("odd0", sys.path()));  // one not a number
}
