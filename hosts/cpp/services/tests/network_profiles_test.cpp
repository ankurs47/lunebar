#include "lunebar/core/error.hpp"
#include "lunebar/services/network/profiles.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include <catch2/catch_test_macros.hpp>

#include <set>

using namespace lunebar;
using namespace lunebar::services::network;

namespace {

// A manager that adds and deletes at once; the profiles it refuses to delete are listed.
class FakeProfiles final : public ProfileCalls {
public:
    explicit FakeProfiles(std::set<std::string> stuck = {}) : stuck_(std::move(stuck)) {}

    core::Task<std::pair<std::string, std::string>>
    add_and_activate(AllSettings /*settings*/) override {
        co_return std::pair<std::string, std::string>("/profile/new", "/active/new");
    }
    core::Task<std::string> activate(std::string /*profile*/) override {
        co_return "/active/saved";
    }
    core::Task<void> remove(std::string profile) override {
        if (stuck_.contains(profile)) {
            throw core::Error::failed("busy");
        }
        deleted.push_back(std::move(profile));
        co_return;
    }

    std::vector<std::string> deleted;

private:
    std::set<std::string> stuck_;
};

// How a task ended: the error text, or empty; "pending" until it has.
std::string finish(core::Task<void> task) {
    testing::FakeScheduler scheduler;
    core::TaskScope scope;
    auto outcome = std::make_shared<std::string>("pending");
    scope.spawn(
        [](core::Task<void> pending, std::shared_ptr<std::string> out) -> core::Task<void> {
            try {
                co_await std::move(pending);
                *out = "";
            } catch (const core::Error& error) {
                *out = error.what();
            }
        },
        std::move(task), outcome);
    scheduler.run_until_idle();
    return *outcome;
}

// A coroutine of its own: a lambda's captures would be gone once the closure is.
core::Task<void> wait_ended(std::string reason, std::shared_ptr<std::string> seen,
                            std::string active) {
    if (seen) {
        *seen = std::move(active);
    }
    if (!reason.empty()) {
        throw core::Error::failed(reason);
    }
    co_return;
}

WaitActive ends_with(std::string reason, std::shared_ptr<std::string> seen = nullptr) {
    return [reason = std::move(reason), seen = std::move(seen)](std::string active) {
        return wait_ended(reason, seen, std::move(active));
    };
}

} // namespace

TEST_CASE("a new profile whose activation fails is deleted", "[services][network]") {
    const auto calls = std::make_shared<FakeProfiles>();
    CHECK(finish(join(calls, AllSettings{}, ends_with("bad password"))) == "bad password");
    CHECK(calls->deleted == std::vector<std::string>{"/profile/new"});
}

TEST_CASE("a new profile that connects is kept", "[services][network]") {
    const auto calls = std::make_shared<FakeProfiles>();
    CHECK(finish(join(calls, AllSettings{}, ends_with(""))).empty());
    CHECK(calls->deleted.empty());
}

TEST_CASE("a saved profile whose activation fails is kept", "[services][network]") {
    const auto calls = std::make_shared<FakeProfiles>();
    CHECK(finish(join(calls, std::string("/profile/saved"), ends_with("out of range"))) ==
          "out of range");
    CHECK(calls->deleted.empty());
}

TEST_CASE("the wait gets the active connection", "[services][network]") {
    const auto calls = std::make_shared<FakeProfiles>();
    const auto seen = std::make_shared<std::string>();
    CHECK(finish(join(calls, AllSettings{}, ends_with("", seen))).empty());
    CHECK(*seen == "/active/new");
    CHECK(finish(join(calls, std::string("/profile/saved"), ends_with("", seen))).empty());
    CHECK(*seen == "/active/saved");
}

TEST_CASE("a profile that can't be deleted does not hide the join's failure",
          "[services][network]") {
    const auto calls = std::make_shared<FakeProfiles>(std::set<std::string>{"/profile/new"});
    CHECK(finish(join(calls, AllSettings{}, ends_with("bad password"))) == "bad password");
}

TEST_CASE("forgetting deletes every profile, even after one fails", "[services][network]") {
    const auto calls = std::make_shared<FakeProfiles>(std::set<std::string>{"/profile/b"});
    const auto result = finish(remove_all(calls, {"/profile/a", "/profile/b", "/profile/c"}));
    CHECK(calls->deleted == std::vector<std::string>{"/profile/a", "/profile/c"});
    CHECK(result == "1 of 3 profiles stayed: busy");
}

TEST_CASE("forgetting every profile is ok", "[services][network]") {
    const auto calls = std::make_shared<FakeProfiles>();
    CHECK(finish(remove_all(calls, {"/profile/a", "/profile/b"})).empty());
    CHECK(calls->deleted == std::vector<std::string>{"/profile/a", "/profile/b"});
}
