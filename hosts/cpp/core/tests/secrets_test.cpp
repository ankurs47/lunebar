#include "lunebar/core/error.hpp"
#include "lunebar/core/secrets.hpp"
#include "lunebar/testing/fake_keyring.hpp"
#include "lunebar/testing/fake_scheduler.hpp"
#include "lunebar/testing/fake_secret_files.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <filesystem>

using namespace std::chrono_literals;
using namespace lunebar;
namespace fs = std::filesystem;

namespace {

fs::path config_dir() {
    return "/cfg";
}

struct Looked {
    std::optional<std::optional<std::string>> found;
    std::string error;
};

Looked look_up(core::Keyring* keyring, testing::FakeSecretFiles& files, const std::string& name) {
    testing::FakeScheduler scheduler;
    core::ThreadPool pool{1};
    Looked out;
    core::TaskScope scope;
    scope.spawn(
        [](core::Keyring* ring, core::SecretFiles& read, core::ThreadPool& workers,
           core::Scheduler& loop, std::string asked, Looked& result) -> core::Task<void> {
            result.found = co_await core::lookup_secret(ring, read, workers, loop, config_dir(),
                                                        std::move(asked), {});
        }(keyring, files, pool, scheduler, name, out),
        [&out](const core::Error& error) { out.error = error.what(); });
    while (scope.active_count() > 0) {
        REQUIRE(scheduler.wait_and_drain(2s));
    }
    return out;
}

} // namespace

TEST_CASE("the keyring comes first", "[core][secrets]") {
    testing::FakeSecretFiles files;
    files.set(config_dir() / "secrets" / "token", "from-file\n");
    testing::FakeKeyring keyring;
    keyring.set("token", "from-keyring");
    CHECK(look_up(&keyring, files, "token").found == std::optional<std::string>("from-keyring"));
}

TEST_CASE("the file answers when the keyring has none or fails", "[core][secrets]") {
    testing::FakeSecretFiles files;
    files.set(config_dir() / "secrets" / "token", "from-file\r\n\n");
    testing::FakeKeyring empty;
    CHECK(look_up(&empty, files, "token").found == std::optional<std::string>("from-file"));
    testing::FakeKeyring broken;
    broken.fail("no service");
    CHECK(look_up(&broken, files, "token").found == std::optional<std::string>("from-file"));
    CHECK(look_up(nullptr, files, "token").found == std::optional<std::string>("from-file"));
}

TEST_CASE("an unset secret is nothing; a failed keyring without a file is an error",
          "[core][secrets]") {
    testing::FakeSecretFiles files;
    testing::FakeKeyring empty;
    const auto unset = look_up(&empty, files, "token");
    REQUIRE(unset.found);
    CHECK_FALSE(unset.found->has_value());
    testing::FakeKeyring broken;
    broken.fail("no service");
    CHECK(look_up(&broken, files, "token").error == "secret: no service");
}

TEST_CASE("a file the reader refuses is an error", "[core][secrets]") {
    testing::FakeSecretFiles files;
    files.refuse(config_dir() / "secrets" / "token", "secret: token is readable by others");
    CHECK(look_up(nullptr, files, "token").error == "secret: token is readable by others");
}

TEST_CASE("names are one path component", "[core][secrets]") {
    testing::FakeSecretFiles files;
    const std::vector<std::string> bad{"", ".", "..", "a/b", "../x", std::string("a\0b", 3)};
    for (const auto& name : bad) {
        CHECK_THAT(look_up(nullptr, files, name).error,
                   Catch::Matchers::StartsWith("secret: bad name"));
    }
}
