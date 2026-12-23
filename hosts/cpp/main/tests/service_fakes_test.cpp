#include "lunebar/contract/host_error.hpp"

#include "../src/service_fakes.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

using namespace lunebar;
using contract::Value;

namespace {

class Recording final : public app::ServiceFake {
public:
    void set(const Value& snapshot) override { snapshots.push_back(snapshot); }
    Value take_requests() override { return Value::array({Value("asked")}); }
    Value following() override { return {true}; }

    std::vector<Value> snapshots;
};

} // namespace

TEST_CASE("the generic hooks reach the fake of the named service", "[main][fakes]") {
    app::ServiceFakes fakes;
    auto recording = std::make_unique<Recording>();
    const auto* const seen = recording.get();
    fakes.add("gadget", std::move(recording));
    CHECK(fakes.fake_service("gadget", Value("a"), Value::object()).is_null());
    REQUIRE(seen->snapshots.size() == 1);
    CHECK(seen->snapshots[0] == Value("a"));
    CHECK(fakes.requests("gadget") == Value::array({Value("asked")}));
    CHECK(fakes.following("gadget") == Value(true));
}

TEST_CASE("a service with no fake is refused by name", "[main][fakes]") {
    app::ServiceFakes fakes;
    CHECK_THROWS_WITH(fakes.fake_service("nope", Value(), Value::object()),
                      "no fake service 'nope'");
    CHECK_THROWS_AS(fakes.requests("nope"), contract::HostError);
    CHECK_THROWS_AS(fakes.following("nope"), contract::HostError);
}

TEST_CASE("a fake without an on_follow option says so", "[main][fakes]") {
    app::ServiceFakes fakes;
    fakes.add("gadget", std::make_unique<Recording>());
    CHECK_THROWS_WITH(
        fakes.fake_service("gadget", Value(), Value::object({{"on_follow", Value(true)}})),
        "'gadget' has no on_follow option");
}

namespace {

class Followed final : public app::ServiceFake {
public:
    void set(const Value& /*snapshot*/) override {}
    bool set_on_follow(const Value& snapshot) override {
        if (!snapshot.is_null()) {
            throw contract::HostError::invalid("snapshot: expected null");
        }
        return true;
    }
    Value take_requests() override { return {}; }
    Value following() override { return {}; }
};

} // namespace

TEST_CASE("a fake's own complaint about its snapshot is not taken for a missing option",
          "[main][fakes]") {
    app::ServiceFakes fakes;
    fakes.add("gadget", std::make_unique<Followed>());
    const auto on_follow = Value::object({{"on_follow", Value(true)}});
    CHECK(fakes.fake_service("gadget", Value(), on_follow).is_null());
    CHECK_THROWS_WITH(fakes.fake_service("gadget", Value(1), on_follow), "snapshot: expected null");
}
