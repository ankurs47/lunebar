#include "lunebar/services/compositor/hyprland/requests.hpp"

#include <charconv>
#include <format>

namespace lunebar::services::compositor::hyprland {

namespace {

using Text = std::expected<std::string, std::string>;
using Id = std::expected<std::int64_t, std::string>;

Id workspace(const std::string& id) {
    std::int64_t number = 0;
    const auto* const end = id.data() + id.size();
    const auto [stop, error] = std::from_chars(id.data(), end, number);
    if (error != std::errc() || stop != end) {
        return std::unexpected(std::format("no such workspace: \"{}\"", id));
    }
    return number;
}

// A window selector: `address:0x…`.
Text window(const std::string& id) {
    std::uint64_t address = 0;
    const auto* const end = id.data() + id.size();
    const auto [stop, error] = std::from_chars(id.data(), end, address, 16);
    if (error != std::errc() || stop != end || id.empty()) {
        return std::unexpected(std::format("no such window: \"{}\"", id));
    }
    return std::format("address:0x{}", id);
}

// Moving a window leaves focus where it is: the window is brought, not followed.
Text lua(const Command& command) {
    using Kind = Command::Kind;
    switch (command.kind) {
    case Kind::FocusWorkspace:
        return workspace(command.id).transform([](std::int64_t id) {
            return std::format("focus({{ workspace = {} }})", id);
        });
    case Kind::FocusWindow:
        return window(command.id).transform([](const std::string& id) {
            return std::format("focus({{ window = \"{}\" }})", id);
        });
    case Kind::CloseWindow:
        return window(command.id).transform([](const std::string& id) {
            return std::format("window.close({{ window = \"{}\" }})", id);
        });
    case Kind::MoveWindow: {
        const auto target = workspace(command.workspace);
        const auto id = window(command.id);
        if (!target) {
            return std::unexpected(target.error());
        }
        if (!id) {
            return std::unexpected(id.error());
        }
        return std::format("window.move({{ workspace = {}, window = \"{}\", follow = false }})",
                           *target, *id);
    }
    case Kind::PowerOffMonitors:
        return "dpms({ action = \"off\" })";
    case Kind::Quit:
        return "exit()";
    default:
        return std::unexpected(std::format("{} isn't a dispatcher", command.name()));
    }
}

Text hyprlang(const Command& command) {
    using Kind = Command::Kind;
    switch (command.kind) {
    case Kind::FocusWorkspace:
        return workspace(command.id).transform([](std::int64_t id) {
            return std::format("workspace {}", id);
        });
    case Kind::FocusWindow:
        return window(command.id).transform([](const std::string& id) {
            return std::format("focuswindow {}", id);
        });
    case Kind::CloseWindow:
        return window(command.id).transform([](const std::string& id) {
            return std::format("closewindow {}", id);
        });
    case Kind::MoveWindow: {
        const auto target = workspace(command.workspace);
        const auto id = window(command.id);
        if (!target) {
            return std::unexpected(target.error());
        }
        if (!id) {
            return std::unexpected(id.error());
        }
        return std::format("movetoworkspacesilent {},{}", *target, *id);
    }
    case Kind::PowerOffMonitors:
        return "dpms off";
    case Kind::Quit:
        return "exit";
    default:
        return std::unexpected(std::format("{} isn't a dispatcher", command.name()));
    }
}

} // namespace

std::expected<std::string, std::string> request(const Command& command, Syntax syntax) {
    using Kind = Command::Kind;
    switch (command.kind) {
    // Not a dispatcher: the same whatever the config. `current` is the main keyboard.
    case Kind::SetKeyboardLayout:
        return std::format("switchxkblayout current {}", command.index);
    case Kind::NextKeyboardLayout:
        return "switchxkblayout current next";
    case Kind::ToggleOverview:
        return std::unexpected("Hyprland has no overview");
    default:
        break;
    }
    if (syntax == Syntax::Lua) {
        return lua(command).transform(
            [](const std::string& call) { return "dispatch hl.dsp." + call; });
    }
    return hyprlang(command).transform([](const std::string& call) { return "dispatch " + call; });
}

} // namespace lunebar::services::compositor::hyprland
