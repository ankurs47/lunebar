#include "lunebar/services/caps.hpp"

#include <algorithm>
#include <format>
#include <iterator>
#include <ranges>
#include <utility>

namespace lunebar::services {

std::string_view name_of(Cap cap) noexcept {
    switch (cap) {
    case Cap::Workspaces:
        return "workspaces";
    case Cap::Windows:
        return "windows";
    case Cap::WindowWorkspaces:
        return "window_workspaces";
    case Cap::MoveWindows:
        return "move_windows";
    case Cap::Urgent:
        return "urgent";
    case Cap::Fullscreen:
        return "fullscreen";
    case Cap::Columns:
        return "columns";
    case Cap::KeyboardLayout:
        return "keyboard_layout";
    case Cap::Modes:
        return "modes";
    case Cap::Overview:
        return "overview";
    case Cap::PowerOffMonitors:
        return "power_off_monitors";
    case Cap::Quit:
        return "quit";
    case Cap::Blur:
        return "blur";
    case Cap::PopupKeys:
        return "popup_keys";
    case Cap::EntryKeys:
        return "entry_keys";
    case Cap::WindowCapture:
        return "window_capture";
    case Cap::StayAwake:
        return "stay_awake";
    }
    std::unreachable();
}

std::optional<Cap> cap_named(std::string_view name) noexcept {
    const auto* const found = std::ranges::find(kAllCaps, name, name_of);
    return found != kAllCaps.end() ? std::optional(*found) : std::nullopt;
}

std::vector<Cap> Caps::missing() const {
    std::vector<Cap> absent;
    std::ranges::copy_if(kAllCaps, std::back_inserter(absent),
                         [this](Cap cap) { return !has(cap); });
    return absent;
}

namespace {

std::string_view trimmed(std::string_view text) {
    constexpr std::string_view kSpace = " \t";
    const auto first = text.find_first_not_of(kSpace);
    return first == std::string_view::npos
               ? std::string_view()
               : text.substr(first, text.find_last_not_of(kSpace) - first + 1);
}

} // namespace

Caps::Restricted Caps::restricted_by(std::string_view spec) const {
    Restricted result{.caps = *this, .problems = {}};
    for (const auto part : std::views::split(spec, ',')) {
        const auto item = trimmed(std::string_view(part));
        if (item.empty()) {
            continue;
        }
        if (!item.starts_with('-')) {
            result.problems.push_back(std::format(
                "LUNEBAR_CAPS: {}: capabilities can only be removed (-{})", item, item));
        } else if (const auto cap = cap_named(item.substr(1))) {
            result.caps = result.caps.without(*cap);
        } else {
            result.problems.push_back(
                std::format("LUNEBAR_CAPS: unknown capability {}", item.substr(1)));
        }
    }
    return result;
}

contract::Value Caps::to_value() const {
    contract::ValueObject fields;
    for (const Cap cap : kAllCaps) {
        fields.emplace_back(std::string(name_of(cap)), contract::Value(has(cap)));
    }
    return contract::Value::object(std::move(fields));
}

} // namespace lunebar::services
