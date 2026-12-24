#include "lunebar/core/thread_pool.hpp"
#include "lunebar/services/sensors/chips.hpp"
#include "lunebar/services/sensors/service.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <thread>
#include <unistd.h>

using namespace lunebar;
using namespace lunebar::services::sensors;
using namespace std::chrono_literals;
using contract::Value;

namespace {

Reading temperature(std::string id, std::string chip, std::string label, double value) {
    return {.id = std::move(id),
            .chip = std::move(chip),
            .label = std::move(label),
            .kind = Kind::Temperature,
            .value = value,
            .high = std::nullopt,
            .critical = 100.0};
}

struct Faked {
    testing::FakeScheduler scheduler;
    std::shared_ptr<FakeBackend> fake = std::make_shared<FakeBackend>();
    std::shared_ptr<SensorsService> service = SensorsService::make(scheduler, fake);

    Faked() {
        service->feeds()->set_linger(0ms);
        fake->set({.readings = {temperature("asusec/temp2", "asusec", "CPU", 43.0),
                                temperature("k10temp/temp1", "k10temp", "Tctl", 52.0),
                                temperature("k10temp/temp3", "k10temp", "Tccd1", 49.0)}});
    }
    [[nodiscard]] Value value(std::string_view field) const {
        return service->published()->values().get(field);
    }
    bool choose(std::string_view chip, std::string_view label) const {
        return service
            ->set_option("temperature", Value::object({{"chip", std::string(chip)},
                                                       {"label", std::string(label)}}))
            .has_value();
    }
};

} // namespace

TEST_CASE("the cpu is the first known driver", "[services][sensors]") {
    const Faked f;
    CHECK(f.value("cpu") == Value("k10temp/temp1"));
    CHECK(f.value("temperature") == Value(52.0));
    CHECK(f.value("available") == Value(true));
}

TEST_CASE("a chosen input wins and a missing one is none", "[services][sensors]") {
    const Faked f;
    REQUIRE(f.choose("asusec", "CPU"));
    CHECK(f.value("temperature") == Value(43.0));
    REQUIRE(f.choose("k10temp", "Tdie"));
    CHECK(f.value("cpu").is_null()); // not there: no guess
    CHECK_FALSE(f.service->set_option("temperature", Value("k10temp")));
    f.service->reset_option("temperature");
    CHECK(f.value("cpu") == Value("k10temp/temp1"));
}

TEST_CASE("no readings is unavailable", "[services][sensors]") {
    const Faked f;
    f.fake->set({});
    CHECK(f.value("available") == Value(false));
    CHECK(f.value("temperature").is_null());
}

TEST_CASE("the interval is checked and reaches each backend", "[services][sensors]") {
    const Faked f;
    CHECK_FALSE(f.service->set_option("interval", Value(0.5)));
    CHECK_FALSE(f.service->set_option("interval", Value(1e300)));
    REQUIRE(f.service->set_option("interval", Value(std::int64_t{3})));
    CHECK(f.fake->take_requests() == std::vector<double>{3.0});
    const auto swapped = std::make_shared<FakeBackend>();
    f.service->use_backend(swapped);
    CHECK(swapped->take_requests() == std::vector<double>{3.0});
    f.service->reset_option("interval");
    CHECK(swapped->take_requests() == std::vector<double>{2.0});
}

TEST_CASE("only interval and temperature are options", "[services][sensors]") {
    CHECK(SensorsService::check_option("interval", Value(std::int64_t{5})));
    CHECK_FALSE(SensorsService::check_option("speed", Value(std::int64_t{5})));
}

namespace {

/// A hwmon folder with one chip, for the real backend.
struct Folder {
    std::filesystem::path dir;

    Folder() {
        auto pattern = (std::filesystem::temp_directory_path() / "lunebar-chips-XXXXXX").string();
        REQUIRE(mkdtemp(pattern.data()) != nullptr);
        dir = pattern;
        std::filesystem::create_directory(dir / "hwmon0");
        std::ofstream(dir / "hwmon0" / "name") << "k10temp\n";
        set("52000");
    }
    ~Folder() {
        std::error_code ignored;
        std::filesystem::remove_all(dir, ignored);
    }
    Folder(const Folder&) = delete;
    Folder& operator=(const Folder&) = delete;

    void set(const std::string& text) const {
        std::ofstream(dir / "hwmon0" / "temp1_input") << text << '\n';
    }
};

struct ChipsFixture {
    testing::FakeScheduler scheduler;
    core::ThreadPool pool{1};
    Folder folder;
    std::shared_ptr<Chips> chips = Chips::make(scheduler, pool, folder.dir);
    int delivered = 0;

    ChipsFixture() {
        chips->listen([this] { ++delivered; });
    }

    // Waits for the next reading the pool made to be delivered. Counted, not compared with the
    // count at the call: a fast pool's reading may be delivered inside the `advance` that asked
    // for it, before this is called.
    void deliver() {
        ++awaited_;
        while (delivered < awaited_) {
            REQUIRE(scheduler.wait_and_drain(30s));
        }
    }

private:
    int awaited_ = 0;
};

} // namespace

TEST_CASE("the chips are read while followed and again every interval", "[services][sensors]") {
    ChipsFixture r;
    CHECK(r.chips->snapshot().readings.empty());
    r.chips->follow(true);
    r.deliver();
    REQUIRE(r.chips->snapshot().readings.size() == 1);
    CHECK(r.chips->snapshot().readings[0].value == 52.0);
    r.folder.set("60000");
    r.scheduler.advance(kDefaultInterval);
    r.deliver();
    CHECK(r.chips->snapshot().readings[0].value == 60.0);
    // The same reading again is no change.
    r.scheduler.advance(kDefaultInterval);
    r.scheduler.run_until_idle();
    r.chips->follow(false);
    CHECK_FALSE(r.chips->timer_pending());
}

TEST_CASE("a reading that comes after a stop is dropped", "[services][sensors]") {
    ChipsFixture r;
    r.chips->follow(true);
    r.chips->follow(false);
    std::this_thread::sleep_for(50ms);
    r.scheduler.run_until_idle();
    CHECK(r.delivered == 0);
}
