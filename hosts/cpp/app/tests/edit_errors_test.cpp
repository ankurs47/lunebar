#include "lunebar/app/edit_errors.hpp"
#include "lunebar/testing/fake_notifier.hpp"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

using namespace lunebar;
using app::EditErrors;
using testing::FakeNotifier;
using Call = FakeNotifier::Call;

namespace {

struct Errors {
    FakeNotifier notifier;
    std::shared_ptr<EditErrors> errors = EditErrors::create(notifier);

    Errors() { errors->config_ran(true, std::nullopt); }

    static Call shown(std::uint32_t replaces, const std::string& body) {
        return {"show", replaces, EditErrors::kSummary, body};
    }
};

} // namespace

TEST_CASE("a failure shows one notification", "[edit_errors]") {
    Errors a;
    a.errors->config_failed("init.js:3: oops");
    CHECK(a.notifier.calls == std::vector{Errors::shown(0, "init.js:3: oops")});

    Errors b;
    b.errors->styles_parsed({"style.css:1: bad", "style.css:2: worse"});
    CHECK(b.notifier.calls ==
          std::vector{Errors::shown(0, "style.css:1: bad\nstyle.css:2: worse")});
}

TEST_CASE("a broken init.js at startup shows one", "[edit_errors]") {
    FakeNotifier notifier;
    const auto errors = EditErrors::create(notifier);
    errors->config_ran(true, "init.js:1: oops");
    CHECK(notifier.calls == std::vector{Errors::shown(0, "init.js:1: oops")});
}

TEST_CASE("config and styles errors share one notification, six lines each", "[edit_errors]") {
    Errors e;
    e.errors->config_failed("l1\nl2\nl3\nl4\nl5\nl6\nl7");
    e.errors->styles_parsed({"s1"});
    REQUIRE(e.notifier.calls.size() == 2);
    CHECK(e.notifier.calls[1] == Errors::shown(FakeNotifier::kId, "l1\nl2\nl3\nl4\nl5\nl6\n\ns1"));
}

TEST_CASE("fixing the errors closes the notification", "[edit_errors]") {
    Errors e;
    e.errors->config_failed("oops");
    e.errors->config_ran(true, std::nullopt);
    CHECK(e.notifier.calls.back() == Call{"close", FakeNotifier::kId, "", ""});
}

TEST_CASE("a config that turns notify_errors off shows nothing", "[edit_errors]") {
    FakeNotifier notifier;
    const auto errors = EditErrors::create(notifier);
    errors->config_ran(false, "init.js:1: oops");
    CHECK(notifier.calls.empty());
    errors->styles_parsed({"style.css:1: bad"});
    CHECK(notifier.calls.empty());
}

TEST_CASE("the same error again is not shown again", "[edit_errors]") {
    Errors e;
    e.errors->config_ran(true, "oops");
    e.errors->config_ran(true, "oops");
    CHECK(e.notifier.calls.size() == 1);
}

TEST_CASE("a change while one is being shown waits for it", "[edit_errors]") {
    Errors e;
    e.notifier.hold = true;
    e.errors->config_failed("first");
    e.errors->config_failed("second");
    REQUIRE(e.notifier.calls.size() == 1);
    e.notifier.finish();
    REQUIRE(e.notifier.calls.size() == 2);
    CHECK(e.notifier.calls[1] == Errors::shown(FakeNotifier::kId, "second"));
}

TEST_CASE("an answer after the errors are gone is ignored", "[edit_errors]") {
    FakeNotifier notifier;
    notifier.hold = true;
    {
        const auto errors = EditErrors::create(notifier);
        errors->config_failed("oops");
    }
    notifier.finish();
    CHECK(notifier.calls.size() == 1);
}
