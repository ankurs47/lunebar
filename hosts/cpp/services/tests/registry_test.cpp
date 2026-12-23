#include "lunebar/services/options.hpp"
#include "lunebar/services/registry.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <limits>

using namespace lunebar;
using contract::Value;
using contract::services::FieldKind;
using contract::services::FieldSpec;
using contract::services::ServiceTable;
using services::Registry;

namespace {

constexpr std::array<FieldSpec, 2> kFields = {{
    {"name", FieldKind::Constant, "", "", false},
    {"max_volume", FieldKind::Value, "", "level", false},
}};
constexpr ServiceTable kTable = {"audio", kFields, {}, {}};
constexpr ServiceTable kTray = {"tray", {}, {}, {}};

class Audio final : public services::Service {
public:
    explicit Audio(core::Scheduler& scheduler)
        : published_(services::Published::make_ready(kTable, {Value("audio"), Value(100.0)})),
          feeds_(services::Feeds::make(scheduler, {"level"})) {}

    [[nodiscard]] std::shared_ptr<services::Published> published() const override {
        return published_;
    }
    [[nodiscard]] std::shared_ptr<services::Feeds> feeds() const override { return feeds_; }

    std::expected<void, std::string> set_option(std::string_view name,
                                                const Value& value) override {
        if (name != "max_volume") {
            return std::unexpected("not an option");
        }
        published_->publish({Value("audio"), Value(value.as_f64().value())});
        return {};
    }
    void reset_option(std::string_view /*name*/) override {
        published_->publish({Value("audio"), Value(100.0)});
    }
    [[nodiscard]] double max_volume() const {
        return published_->values().get("max_volume").as_f64().value();
    }

private:
    std::shared_ptr<services::Published> published_;
    std::shared_ptr<services::Feeds> feeds_;
};

class Tray final : public services::Service {
public:
    [[nodiscard]] std::shared_ptr<services::Published> published() const override {
        return published_;
    }

private:
    std::shared_ptr<services::Published> published_ = services::Published::make_ready(kTray, {});
};

struct Fixture {
    testing::FakeScheduler scheduler;
    Registry registry;
    int audio_made = 0;

    Fixture() {
        registry.add_always_on(std::make_shared<Tray>());
        registry.add(
            {.name = "audio",
             .options = {"max_volume"},
             .check = [](std::string_view, const Value& value) -> std::expected<void, std::string> {
                 if (!value.as_f64()) {
                     return std::unexpected("a number");
                 }
                 return {};
             },
             .lingers = true,
             .make = [this]() -> std::shared_ptr<services::Service> {
                 ++audio_made;
                 return std::make_shared<Audio>(scheduler);
             }});
    }

    Value options(std::initializer_list<std::pair<std::string, Value>> entries) {
        return Value::object(contract::ValueObject(entries));
    }
    double max_volume() { return registry.typed<Audio>("audio")->max_volume(); }
};

std::string error_of(const std::expected<void, std::string>& result) {
    return result ? std::string() : result.error();
}

} // namespace

TEST_CASE("option keys are checked without making the service", "[services][registry]") {
    Fixture f;
    CHECK(f.registry.configure("audio", f.options({{"max_volume", Value(std::int64_t{150})}})));
    CHECK(f.registry.configure("audio", f.options({{"linger", Value(std::int64_t{0})}})));
    CHECK(error_of(f.registry.configure("audio", f.options({{"max", Value(std::int64_t{1})}}))) ==
          "services.audio.max: unknown option; options: linger, max_volume");
    CHECK(error_of(f.registry.configure("tray", f.options({{"linger", Value(std::int64_t{1})}})))
              .contains("takes none"));
    CHECK_FALSE(f.registry.configure("nope", f.options({})));
    CHECK(f.audio_made == 0); // configuring made nothing
}

TEST_CASE("values are checked before the service is made", "[services][registry]") {
    Fixture f;
    const auto linger = [&](Value value) {
        return f.registry.configure("audio", f.options({{"linger", std::move(value)}}));
    };
    CHECK_FALSE(linger(Value(std::int64_t{-1})));
    CHECK_FALSE(linger(Value(1e300))); // too long, no overflow
    CHECK_FALSE(linger(Value(std::numeric_limits<double>::quiet_NaN())));
    CHECK_FALSE(linger(Value(5e6))); // over u32 ms
    CHECK_FALSE(f.registry.configure("audio", f.options({{"max_volume", Value("x")}})));
    CHECK(f.audio_made == 0);
}

TEST_CASE("a config with a bad entry changes nothing", "[services][registry]") {
    Fixture f;
    CHECK(f.registry.configure_all(
        f.options({{"audio", f.options({{"max_volume", Value(std::int64_t{150})}})}})));
    CHECK(f.max_volume() == 150.0);

    const auto bad = f.options({{"audio", f.options({{"max_volume", Value(std::int64_t{120})}})},
                                {"tray", f.options({{"linger", Value(std::int64_t{1})}})}});
    CHECK_FALSE(f.registry.configure_all(bad));
    CHECK(f.max_volume() == 150.0); // the reload left it alone
    CHECK_FALSE(
        f.registry.configure_all(f.options({{"audio", f.options({{"max_volume", Value("x")}})}})));
    CHECK(f.max_volume() == 150.0);
}

TEST_CASE("options wait for the service and omitted ones go back to their defaults",
          "[services][registry]") {
    Fixture f;
    CHECK(f.registry.configure("audio", f.options({{"max_volume", Value(std::int64_t{150})}})));
    CHECK(f.audio_made == 0);
    CHECK(f.max_volume() == 150.0); // applied when made
    CHECK(f.audio_made == 1);
    CHECK(f.registry.configure_all(f.options({}))); // a reload without options
    CHECK(f.max_volume() == 100.0);
    CHECK(f.registry.configure_all(
        f.options({{"audio", f.options({{"max_volume", Value(std::int64_t{120})}})}})));
    CHECK(f.max_volume() == 120.0);
    CHECK(f.audio_made == 1); // kept across reloads
}

TEST_CASE("configuring all leaves unread services unmade and refuses unknown ones",
          "[services][registry]") {
    Fixture f;
    CHECK(f.registry.configure_all(f.options({{"audio", f.options({})}})));
    CHECK(f.audio_made == 0);
    CHECK(error_of(f.registry.configure_all(f.options({{"nope", f.options({})}}))) ==
          "services.nope: no such service");
    CHECK(error_of(f.registry.configure_all(Value("x"))) == "services: an object of services");
}

TEST_CASE("a linger option reaches the feeds, and a reload without it restores the default",
          "[services][registry]") {
    Fixture f;
    CHECK(f.registry.configure_all(f.options({{"audio", f.options({{"linger", Value(0.0)}})}})));
    const auto feeds = f.registry.get("audio")->feeds();
    feeds->acquire("level").reset();
    CHECK_FALSE(feeds->running("level")); // no linger
    CHECK(f.registry.configure_all(f.options({})));
    feeds->acquire("level").reset();
    CHECK(feeds->running("level")); // the default linger
}

TEST_CASE("only started services are described", "[services][registry]") {
    Fixture f;
    const auto names = [&] {
        std::vector<std::string> found;
        for (const auto& service : f.registry.describe().items()) {
            found.emplace_back(*service.get("name").as_str());
        }
        return found;
    };
    CHECK(names() == std::vector<std::string>{"tray"});
    (void)f.registry.get("audio");
    CHECK(names() == std::vector<std::string>{"tray", "audio"});
    CHECK_FALSE(f.registry.describe().items()[1].get("feeds").items().empty());
}

TEST_CASE("linger and interval take seconds the timers can hold", "[services][options]") {
    CHECK(services::linger(Value(std::int64_t{10})).value() == std::chrono::seconds(10));
    CHECK(services::linger(Value(0.5)).value() == std::chrono::milliseconds(500));
    CHECK_FALSE(services::linger(Value("1")));
    CHECK(services::interval(Value(std::int64_t{1})).value() == std::chrono::seconds(1));
    CHECK_FALSE(services::interval(Value(0.5)));
}

TEST_CASE("wrong arguments speak to the config and failures carry a short reason",
          "[services][options]") {
    const auto usage = services::for_config(contract::HostError::invalid("audio: no method 'x'"));
    CHECK(usage.js_name() == "TypeError");
    CHECK(std::string_view(usage.what()) == "audio: no method 'x'");
    CHECK(services::for_config(contract::HostError::failed("down")).js_name() == "Error");
    const auto failed = services::action_failed("network", "join", "secrets were required");
    CHECK(std::string_view(failed.what()) == "network: join: secrets were required");
    CHECK(failed.reason() == "Secrets were required");
}
