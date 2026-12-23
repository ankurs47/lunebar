#include "lunebar/services/caps.hpp"

#include <algorithm>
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

contract::Value Caps::to_value() const {
    contract::ValueObject fields;
    for (const Cap cap : kAllCaps) {
        fields.emplace_back(std::string(name_of(cap)), contract::Value(has(cap)));
    }
    return contract::Value::object(std::move(fields));
}

} // namespace lunebar::services
