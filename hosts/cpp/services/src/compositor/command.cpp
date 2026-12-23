#include "lunebar/services/compositor/command.hpp"

#include <format>
#include <utility>

namespace lunebar::services::compositor {

Command Command::focus_workspace(std::string id) {
    return {.kind = Kind::FocusWorkspace, .id = std::move(id), .workspace = {}, .index = 0};
}

Command Command::focus_window(std::string id) {
    return {.kind = Kind::FocusWindow, .id = std::move(id), .workspace = {}, .index = 0};
}

Command Command::close_window(std::string id) {
    return {.kind = Kind::CloseWindow, .id = std::move(id), .workspace = {}, .index = 0};
}

Command Command::move_window(std::string window, std::string workspace) {
    return {.kind = Kind::MoveWindow,
            .id = std::move(window),
            .workspace = std::move(workspace),
            .index = 0};
}

Command Command::set_keyboard_layout(std::size_t index) {
    return {.kind = Kind::SetKeyboardLayout, .id = {}, .workspace = {}, .index = index};
}

Command Command::of(Kind kind) {
    return {.kind = kind, .id = {}, .workspace = {}, .index = 0};
}

std::string_view Command::name() const noexcept {
    switch (kind) {
    case Kind::FocusWorkspace:
        return "focus_workspace";
    case Kind::FocusWindow:
        return "focus_window";
    case Kind::CloseWindow:
        return "close_window";
    case Kind::MoveWindow:
        return "move_window";
    case Kind::SetKeyboardLayout:
        return "set_keyboard_layout_index";
    case Kind::NextKeyboardLayout:
        return "next_keyboard_layout";
    case Kind::ToggleOverview:
        return "toggle_overview";
    case Kind::PowerOffMonitors:
        return "power_off_monitors";
    case Kind::Quit:
        return "quit";
    }
    std::unreachable();
}

Cap Command::needs() const noexcept {
    switch (kind) {
    case Kind::FocusWorkspace:
        return Cap::Workspaces;
    case Kind::FocusWindow:
    case Kind::CloseWindow:
        return Cap::Windows;
    case Kind::MoveWindow:
        return Cap::MoveWindows;
    case Kind::SetKeyboardLayout:
    case Kind::NextKeyboardLayout:
        return Cap::KeyboardLayout;
    case Kind::ToggleOverview:
        return Cap::Overview;
    case Kind::PowerOffMonitors:
        return Cap::PowerOffMonitors;
    case Kind::Quit:
        return Cap::Quit;
    }
    std::unreachable();
}

std::string Command::describe() const {
    switch (kind) {
    case Kind::FocusWorkspace:
        return std::format("FocusWorkspace(\"{}\")", id);
    case Kind::FocusWindow:
        return std::format("FocusWindow(\"{}\")", id);
    case Kind::CloseWindow:
        return std::format("CloseWindow(\"{}\")", id);
    case Kind::MoveWindow:
        return std::format("MoveWindow {{ window: \"{}\", workspace: \"{}\" }}", id, workspace);
    case Kind::SetKeyboardLayout:
        return std::format("SetKeyboardLayout({})", index);
    case Kind::NextKeyboardLayout:
        return "NextKeyboardLayout";
    case Kind::ToggleOverview:
        return "ToggleOverview";
    case Kind::PowerOffMonitors:
        return "PowerOffMonitors";
    case Kind::Quit:
        return "Quit";
    }
    std::unreachable();
}

} // namespace lunebar::services::compositor
