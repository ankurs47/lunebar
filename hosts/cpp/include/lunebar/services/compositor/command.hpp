#pragma once

// Compositor commands (`svc.compositor` methods): each returns at once and is confirmed by the
// lists changing; a backend logs a failure.

#include "lunebar/services/caps.hpp"

#include <cstddef>
#include <string>
#include <string_view>

namespace lunebar::services::compositor {

/// What JS asked for. Ids are the lists' ids.
struct Command {
    enum class Kind : unsigned char {
        FocusWorkspace,
        FocusWindow,
        CloseWindow,
        MoveWindow,
        SetKeyboardLayout,
        NextKeyboardLayout,
        ToggleOverview,
        PowerOffMonitors,
        Quit,
    };

    Kind kind = Kind::Quit;
    /// The workspace's, or the window's.
    std::string id;
    /// The workspace a window moves to.
    std::string workspace;
    std::size_t index = 0;

    [[nodiscard]] static Command focus_workspace(std::string id);
    [[nodiscard]] static Command focus_window(std::string id);
    [[nodiscard]] static Command close_window(std::string id);
    [[nodiscard]] static Command move_window(std::string window, std::string workspace);
    [[nodiscard]] static Command set_keyboard_layout(std::size_t index);
    [[nodiscard]] static Command of(Kind kind);

    /// The JS method's name, for errors.
    [[nodiscard]] std::string_view name() const noexcept;
    /// The capability the backend must have to run it.
    [[nodiscard]] Cap needs() const noexcept;
    /// As text, for a test to read back: `FocusWorkspace("4")`.
    [[nodiscard]] std::string describe() const;

    [[nodiscard]] bool operator==(const Command&) const = default;
};

} // namespace lunebar::services::compositor
