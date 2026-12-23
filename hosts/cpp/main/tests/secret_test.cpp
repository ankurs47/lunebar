#include "../src/msg.hpp"
#include "../src/secret.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <sstream>

using namespace lunebar::app;
using Catch::Matchers::ContainsSubstring;

// What reaches the keyring is not tested: libsecret needs a session's Secret Service. The checks
// before it are.

TEST_CASE("a secret's name is one path component", "[main][secret]") {
    for (const auto* const name : {"a/b", "..", "."}) {
        std::istringstream in("value");
        std::ostringstream err;
        CHECK(run_secret(SecretAction::Set, name, in, err) == kUsageStatus);
        CHECK_THAT(err.str(), ContainsSubstring("bad name"));
    }
}

TEST_CASE("a secret to set must be on stdin", "[main][secret]") {
    for (const auto* const text : {"", "\n", "\r\n"}) {
        std::istringstream in(text);
        std::ostringstream err;
        CHECK(run_secret(SecretAction::Set, "token", in, err) == 1);
        CHECK(err.str() == "lunebar: secret token: nothing on stdin\n");
    }
}
