#include "lunebar/core/bar_hides.hpp"

#include <algorithm>
#include <format>
#include <ranges>

namespace lunebar::core {

namespace {

std::string bar_names(const std::vector<HideTarget>& bars) {
    std::set<std::string_view> names;
    for (const auto& bar : bars) {
        names.insert(bar.name);
    }
    if (names.empty()) {
        return "none";
    }
    std::string list;
    for (const auto name : names) {
        list += list.empty() ? std::string(name) : ", " + std::string(name);
    }
    return list;
}

// The keys of the windows a command is for.
std::expected<std::vector<std::string>, std::string>
targets(const std::vector<HideTarget>& bars, std::optional<std::string_view> name,
        std::optional<std::string_view> output) {
    std::vector<const HideTarget*> named;
    for (const auto& bar : bars) {
        if (!name || bar.name == *name) {
            named.push_back(&bar);
        }
    }
    if (name && named.empty()) {
        return std::unexpected(std::format("no bar named '{}'; bars: {}", *name, bar_names(bars)));
    }
    std::vector<std::string> keys;
    for (const auto* const bar : named) {
        if (!output || bar->output == *output) {
            keys.push_back(bar->key);
        }
    }
    if (output && keys.empty()) {
        const auto which = name ? std::format("bar '{}' isn't", *name) : std::string("no bar");
        return std::unexpected(std::format("{} on output '{}'", which, *output));
    }
    return keys;
}

} // namespace

std::expected<HideAction, std::string> parse_hide_action(std::optional<std::string_view> word) {
    if (word == "show") {
        return HideAction::Show;
    }
    if (word == "hide") {
        return HideAction::Hide;
    }
    if (word == "toggle") {
        return HideAction::Toggle;
    }
    return std::unexpected("bar: show, hide or toggle");
}

std::expected<void, std::string> BarHides::apply(HideAction action,
                                                 const std::vector<HideTarget>& bars,
                                                 std::optional<std::string_view> name,
                                                 std::optional<std::string_view> output) {
    const auto keys = targets(bars, name, output);
    if (!keys) {
        return std::unexpected(keys.error());
    }
    const bool hide =
        action == HideAction::Hide ||
        (action == HideAction::Toggle &&
         std::ranges::any_of(*keys, [this](const auto& key) { return !contains(key); }));
    for (const auto& key : *keys) {
        if (hide) {
            keys_.insert(key);
        } else {
            keys_.erase(key);
        }
    }
    return {};
}

} // namespace lunebar::core
