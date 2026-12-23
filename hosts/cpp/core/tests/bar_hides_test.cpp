#include "lunebar/core/bar_hides.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar::core;

namespace {

std::vector<HideTarget> bars() {
    return {{.key = "main@A", .name = "main", .output = "A"},
            {.key = "main@B", .name = "main", .output = "B"},
            {.key = "side@A", .name = "side", .output = "A"}};
}

std::vector<std::string> hidden(const BarHides& hides) {
    std::vector<std::string> found;
    for (const auto& bar : bars()) {
        if (hides.contains(bar.key)) {
            found.push_back(bar.key);
        }
    }
    return found;
}

using Keys = std::vector<std::string>;

} // namespace

TEST_CASE("a bar and an output narrow every bar", "[core][hides]") {
    BarHides hides;
    const auto open = bars();
    REQUIRE(hides.apply(HideAction::Hide, open, "main", std::nullopt));
    CHECK(hidden(hides) == Keys{"main@A", "main@B"});
    REQUIRE(hides.apply(HideAction::Show, open, std::nullopt, "B"));
    CHECK(hidden(hides) == Keys{"main@A"});
    REQUIRE(hides.apply(HideAction::Hide, open, std::nullopt, std::nullopt));
    CHECK(hidden(hides).size() == 3);
}

TEST_CASE("toggle hides all while any shows", "[core][hides]") {
    BarHides hides;
    const auto open = bars();
    REQUIRE(hides.apply(HideAction::Hide, open, "side", std::nullopt));
    REQUIRE(hides.apply(HideAction::Toggle, open, std::nullopt, "A"));
    CHECK(hidden(hides) == Keys{"main@A", "side@A"});
    REQUIRE(hides.apply(HideAction::Toggle, open, std::nullopt, "A"));
    CHECK(hidden(hides).empty());
}

TEST_CASE("unknown bars and outputs are errors, and change nothing", "[core][hides]") {
    BarHides hides;
    const auto open = bars();
    const auto error = [&](std::optional<std::string_view> name,
                           std::optional<std::string_view> output) {
        return hides.apply(HideAction::Hide, open, name, output).error();
    };
    CHECK(error("top", std::nullopt) == "no bar named 'top'; bars: main, side");
    CHECK(error(std::nullopt, "C") == "no bar on output 'C'");
    CHECK(error("side", "B") == "bar 'side' isn't on output 'B'");
    CHECK(hides.keys().empty());
    CHECK(hides.apply(HideAction::Hide, {}, std::nullopt, std::nullopt));
    CHECK(hides.apply(HideAction::Hide, {}, "x", std::nullopt).error() ==
          "no bar named 'x'; bars: none");
}

TEST_CASE("the action is one of three words", "[core][hides]") {
    CHECK(parse_hide_action("show") == HideAction::Show);
    CHECK(parse_hide_action("hide") == HideAction::Hide);
    CHECK(parse_hide_action("toggle") == HideAction::Toggle);
    CHECK(parse_hide_action("flip").error() == "bar: show, hide or toggle");
    CHECK(parse_hide_action(std::nullopt).error() == "bar: show, hide or toggle");
}
