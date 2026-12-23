#include "lunebar/core/apps.hpp"
#include "lunebar/testing/fake_apps.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <future>
#include <memory>

using namespace std::chrono_literals;
using namespace lunebar;
using core::AppEntry;

namespace {

AppEntry app(std::string id, std::optional<std::string> wm_class = std::nullopt) {
    return {.id = std::move(id),
            .name = {},
            .icon = std::nullopt,
            .wm_class = std::move(wm_class),
            .actions = {}};
}

std::string found_id(const std::vector<AppEntry>& entries, std::string_view app_id) {
    const auto* found = core::find_app(entries, app_id);
    return found != nullptr ? found->id : "(none)";
}

struct Fixture {
    testing::FakeScheduler scheduler;
    const std::shared_ptr<testing::FakeAppSource> shared_source =
        std::make_shared<testing::FakeAppSource>();
    testing::FakeAppSource& source = *shared_source;
    core::ThreadPool pool{1};
    core::AppIndex index{shared_source, pool, scheduler};
    core::TaskScope scope;

    // Starts a lookup; the answer is in `answers` once the scheduler has run it.
    void ask(std::string app_id) {
        scope.spawn(
            [](std::stop_token stop, core::AppIndex& apps, std::string asked,
               std::vector<std::string>& out) -> core::Task<void> {
                const auto entry = co_await apps.lookup(std::move(asked), stop);
                out.push_back(entry ? entry->id : "(none)");
            },
            std::ref(index), std::move(app_id), std::ref(answers));
    }

    void settle() {
        while (index.reading()) {
            REQUIRE(scheduler.wait_and_drain(2s));
        }
        scheduler.run_until_idle();
    }

    std::vector<std::string> answers;
};

} // namespace

TEST_CASE("an app is found by the most confident match first", "[core][apps]") {
    const std::vector<AppEntry> entries{app("org.gnome.Nautilus"), app("firefox"),
                                        app("code", "Code"), app("org.wezfurlong.wezterm"),
                                        app("Firefox")};
    CHECK(found_id(entries, "Firefox") == "Firefox");
    CHECK(found_id(entries, "FIREFOX") == "firefox");
    CHECK(found_id(entries, "code-oss") == "(none)");
    CHECK(found_id(entries, "Code") == "code");
    CHECK(found_id(entries, "nautilus") == "org.gnome.Nautilus");
    CHECK(found_id(entries, "wezterm") == "org.wezfurlong.wezterm");
    CHECK(found_id(entries, "org.mozilla.firefox") == "firefox");
    CHECK(found_id(entries, "") == "(none)");
}

TEST_CASE("a faked index answers at once", "[core][apps]") {
    Fixture f;
    f.index.fake({app("firefox")});
    const auto hit = f.index.lookup_now("firefox");
    REQUIRE(hit);
    CHECK(hit->has_value());
    const auto miss = f.index.lookup_now("nope");
    REQUIRE(miss);
    CHECK_FALSE(miss->has_value());
    CHECK(f.source.reads() == 0);
}

TEST_CASE("the first lookup reads the apps once and answers every waiter", "[core][apps]") {
    Fixture f;
    f.source.set({app("firefox")});
    CHECK_FALSE(f.index.lookup_now("firefox"));
    CHECK(f.index.reading());
    f.ask("firefox");
    f.ask("nope");
    f.settle();
    CHECK(f.answers == std::vector<std::string>{"firefox", "(none)"});
    CHECK(f.source.reads() == 1);
    CHECK(f.index.lookup_now("firefox"));
}

TEST_CASE("a change after a read has the next lookup read again", "[core][apps]") {
    Fixture f;
    f.source.set({app("firefox")});
    f.ask("firefox");
    f.settle();
    f.source.set({app("firefox"), app("code")});
    f.index.changed();
    f.ask("code");
    f.settle();
    CHECK(f.answers == std::vector<std::string>{"firefox", "code"});
    CHECK(f.source.reads() == 2);
}

TEST_CASE("a change during a read has it start over, and still answers", "[core][apps]") {
    Fixture f;
    f.source.set({app("firefox")});
    f.ask("code");
    f.index.changed();
    f.source.set({app("code")});
    f.settle();
    CHECK(f.answers == std::vector<std::string>{"code"});
    CHECK(f.source.reads() >= 2);
}

TEST_CASE("a failed read forgets the change that came during it", "[core][apps]") {
    Fixture f;
    f.source.fail(core::Error::failed("no apps"));
    CHECK_FALSE(f.index.lookup_now("code")); // starts the read
    f.index.changed();                       // while it runs
    f.settle();
    f.source.succeed();
    f.source.set({app("code")});
    f.ask("code");
    f.settle();
    CHECK(f.answers == std::vector<std::string>{"code"});
    // The read that failed, and the one that worked; not a third for a change it had outlived.
    CHECK(f.source.reads() == 2);
}

TEST_CASE("faking the apps during a read is not undone by it", "[core][apps]") {
    Fixture f;
    f.source.set({app("real")});
    CHECK_FALSE(f.index.lookup_now("faked")); // starts the read of the real apps
    f.index.fake({app("faked")});
    REQUIRE(f.scheduler.wait_and_drain(2s));
    f.scheduler.run_until_idle();
    CHECK(f.index.lookup_now("faked")->has_value());
    CHECK_FALSE(f.index.lookup_now("real")->has_value());
}

TEST_CASE("a stale read that fails leaves the newer read's change note alone", "[core][apps]") {
    Fixture f;
    std::promise<void> started;
    std::promise<void> release;
    std::atomic<bool> first = true;
    f.source.while_reading = [&] {
        if (first.exchange(false)) {
            started.set_value();
            release.get_future().wait(); // read A is held open
        }
    };
    f.source.fail(core::Error::failed("no apps"));
    CHECK_FALSE(f.index.lookup_now("code")); // read A, to fail
    started.get_future().wait();             // A has latched the failure
    f.index.fake({app("faked")});            // A is stale now
    f.index.changed();
    CHECK_FALSE(f.index.lookup_now("code")); // read B
    f.index.changed();                       // B is stale: it must read again
    f.source.succeed();
    f.source.set({app("code")});
    release.set_value();
    f.settle();
    CHECK(f.index.lookup_now("code")->has_value());
    // A, B (thrown away for the change), and C.
    CHECK(f.source.reads() == 3);
}

TEST_CASE("the index can go while a worker is still reading the source", "[core][apps]") {
    std::promise<void> started;
    std::promise<void> release;
    std::weak_ptr<testing::FakeAppSource> weak_source;
    {
        testing::FakeScheduler scheduler;
        core::ThreadPool pool{1};
        {
            auto source = std::make_shared<testing::FakeAppSource>();
            weak_source = source;
            source->set({app("firefox")});
            source->while_reading = [&] {
                started.set_value();
                release.get_future().wait();
            };
            core::AppIndex index{std::move(source), pool, scheduler};
            CHECK_FALSE(index.lookup_now("firefox")); // the read is on the worker now
            started.get_future().wait();
        } // the index and the test's own share of the source are gone; the read has the last
        CHECK_FALSE(weak_source.expired());
        release.set_value();
    } // the pool joins its worker: the read ends and frees the source with its last share
    CHECK(weak_source.expired());
}

TEST_CASE("a lookup that is stopped does not stop the read", "[core][apps]") {
    Fixture f;
    f.source.set({app("firefox")});
    {
        std::stop_source stop;
        core::TaskScope scope;
        scope.spawn(
            [](core::AppIndex& apps, std::stop_token token) -> core::Task<void> {
                (void)co_await apps.lookup("firefox", token);
            },
            std::ref(f.index), stop.get_token());
        stop.request_stop();
        f.scheduler.run_until_idle();
    }
    f.settle();
    CHECK(f.index.lookup_now("firefox"));
}
