#include "lunebar/core/error.hpp"
#include "lunebar/core/secrets.hpp"
#include "lunebar/testing/fake_keyring.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <filesystem>
#include <format>
#include <fstream>

using namespace std::chrono_literals;
using namespace lunebar;
namespace fs = std::filesystem;

namespace {

/// A config directory with a `secrets` folder, removed with it.
struct ConfigDir {
    ConfigDir() : path(fs::temp_directory_path() / std::format("lunebar-secrets-{}", counter++)) {
        fs::create_directories(path / "secrets");
    }
    ~ConfigDir() { fs::remove_all(path); }
    ConfigDir(const ConfigDir&) = delete;
    ConfigDir& operator=(const ConfigDir&) = delete;

    void write(const std::string& name, const std::string& text, fs::perms mode) const {
        std::ofstream(path / "secrets" / name) << text;
        fs::permissions(path / "secrets" / name, mode, fs::perm_options::replace);
    }

    fs::path path;
    static inline int counter = 0;
};

constexpr auto kOwnerOnly = fs::perms::owner_read | fs::perms::owner_write;

struct Looked {
    std::optional<std::optional<std::string>> found;
    std::string error;
};

Looked look_up(core::Keyring* keyring, const ConfigDir& config, const std::string& name) {
    testing::FakeScheduler scheduler;
    core::ThreadPool pool{1};
    Looked out;
    core::TaskScope scope;
    scope.spawn(
        [](core::Keyring* ring, core::ThreadPool& workers, core::Scheduler& loop, fs::path dir,
           std::string asked, Looked& result) -> core::Task<void> {
            result.found = co_await core::lookup_secret(ring, workers, loop, std::move(dir),
                                                        std::move(asked), {});
        }(keyring, pool, scheduler, config.path, name, out),
        [&out](const core::Error& error) { out.error = error.what(); });
    while (scope.active_count() > 0) {
        REQUIRE(scheduler.wait_and_drain(2s));
    }
    return out;
}

} // namespace

TEST_CASE("the keyring comes first", "[core][secrets]") {
    const ConfigDir config;
    config.write("token", "from-file\n", kOwnerOnly);
    testing::FakeKeyring keyring;
    keyring.set("token", "from-keyring");
    CHECK(look_up(&keyring, config, "token").found == std::optional<std::string>("from-keyring"));
}

TEST_CASE("the file answers when the keyring has none or fails", "[core][secrets]") {
    const ConfigDir config;
    config.write("token", "from-file\r\n\n", kOwnerOnly);
    testing::FakeKeyring empty;
    CHECK(look_up(&empty, config, "token").found == std::optional<std::string>("from-file"));
    testing::FakeKeyring broken;
    broken.fail("no service");
    CHECK(look_up(&broken, config, "token").found == std::optional<std::string>("from-file"));
    CHECK(look_up(nullptr, config, "token").found == std::optional<std::string>("from-file"));
}

TEST_CASE("an unset secret is nothing; a failed keyring without a file is an error",
          "[core][secrets]") {
    const ConfigDir config;
    testing::FakeKeyring empty;
    const auto unset = look_up(&empty, config, "token");
    REQUIRE(unset.found);
    CHECK_FALSE(unset.found->has_value());
    testing::FakeKeyring broken;
    broken.fail("no service");
    CHECK(look_up(&broken, config, "token").error == "secret: no service");
}

TEST_CASE("a file others can read is refused without its value", "[core][secrets]") {
    const ConfigDir config;
    config.write("token", "hunter2", kOwnerOnly | fs::perms::group_read);
    const auto looked = look_up(nullptr, config, "token");
    CHECK_THAT(looked.error,
               Catch::Matchers::ContainsSubstring("is readable by others (mode 640)"));
    CHECK_THAT(looked.error, !Catch::Matchers::ContainsSubstring("hunter2"));
}

TEST_CASE("names are one path component", "[core][secrets]") {
    const ConfigDir config;
    const std::vector<std::string> bad{"", ".", "..", "a/b", "../x", std::string("a\0b", 3)};
    for (const auto& name : bad) {
        CHECK_THAT(look_up(nullptr, config, name).error,
                   Catch::Matchers::StartsWith("secret: bad name"));
    }
}
