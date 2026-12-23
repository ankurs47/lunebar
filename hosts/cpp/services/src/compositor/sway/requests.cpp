#include "lunebar/services/compositor/sway/requests.hpp"

#include <charconv>
#include <format>
#include <utility>

namespace lunebar::services::compositor::sway {

namespace {

using Text = std::expected<std::string, std::string>;

Text id_of(const std::string& id) {
    std::uint64_t number = 0;
    const auto* const end = id.data() + id.size();
    const auto [stop, error] = std::from_chars(id.data(), end, number);
    if (error != std::errc() || stop != end) {
        return std::unexpected(std::format("no such id: \"{}\"", id));
    }
    return std::to_string(number);
}

// A command argument in quotes. Sway keeps backslashes in a quoted workspace name (checked on
// 1.12), so a name is quoted with the kind of quote it doesn't contain.
Text quoted(const std::string& argument) {
    for (const char quote : {'"', '\''}) {
        if (!argument.contains(quote)) {
            return std::format("{0}{1}{0}", quote, argument);
        }
    }
    return std::unexpected(std::format("can't name workspace \"{}\" in a sway command", argument));
}

Text workspace_of(const std::string& id, const WorkspaceNames& names) {
    const auto name = names(id);
    if (!name) {
        return std::unexpected(std::format("no such workspace: \"{}\"", id));
    }
    return quoted(*name);
}

Text focus_workspace(const Command& command, const WorkspaceNames& names) {
    // Without the flag, `workspace_auto_back_and_forth` would leave the focused one.
    return workspace_of(command.id, names).transform([](const std::string& name) {
        return std::format("workspace --no-auto-back-and-forth {}", name);
    });
}

Text move_window(const Command& command, const WorkspaceNames& names) {
    const auto window = id_of(command.id);
    if (!window) {
        return window;
    }
    const auto workspace = workspace_of(command.workspace, names);
    if (!workspace) {
        return workspace;
    }
    // Focus stays where it is: the window is brought, not followed.
    return std::format("[con_id={}] move --no-auto-back-and-forth container to workspace {}",
                       *window, *workspace);
}

Text on_window(const Command& command, std::string_view verb) {
    return id_of(command.id).transform([verb](const std::string& id) {
        return std::format("[con_id={}] {}", id, verb);
    });
}

} // namespace

Text request(const Command& command, const WorkspaceNames& names) {
    using Kind = Command::Kind;
    switch (command.kind) {
    case Kind::FocusWorkspace:
        return focus_workspace(command, names);
    case Kind::FocusWindow:
        return on_window(command, "focus");
    case Kind::CloseWindow:
        return on_window(command, "kill");
    case Kind::MoveWindow:
        return move_window(command, names);
    case Kind::SetKeyboardLayout:
        return std::format("input type:keyboard xkb_switch_layout {}", command.index);
    case Kind::NextKeyboardLayout:
        return "input type:keyboard xkb_switch_layout next";
    case Kind::PowerOffMonitors:
        return "output * power off";
    case Kind::Quit:
        return "exit";
    case Kind::ToggleOverview:
        return std::unexpected("sway has no overview");
    }
    std::unreachable();
}

} // namespace lunebar::services::compositor::sway
