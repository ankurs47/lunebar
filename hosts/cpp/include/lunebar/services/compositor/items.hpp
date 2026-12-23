#pragma once

// The compositor's lists (`docs/design/services.md`, `svc.compositor`): the same fields whatever
// the backend. A field the backend can't fill stays at its default.

#include "lunebar/services/source.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace lunebar::services::compositor {

struct Workspace {
    /// The compositor's id.
    std::string id;
    /// 1-based position on its output.
    std::uint32_t index = 0;
    std::optional<std::string> name;
    /// The output's connector name.
    std::optional<std::string> output;
    /// Shown on its output.
    bool active = false;
    bool focused = false;
    bool urgent = false;

    [[nodiscard]] bool operator==(const Workspace&) const = default;
};

struct Window {
    std::string id;
    std::string title;
    std::string app_id;
    /// The workspace's id.
    std::optional<std::string> workspace;
    std::optional<std::string> output;
    bool focused = false;
    bool urgent = false;
    bool floating = false;
    bool fullscreen = false;
    /// Position in a scrolling layout.
    std::optional<std::uint32_t> column;

    [[nodiscard]] bool operator==(const Window&) const = default;
};

struct KeyboardLayouts {
    std::vector<std::string> names;
    /// Index into `names` of the active layout.
    std::optional<std::size_t> current;

    /// The active layout's name.
    [[nodiscard]] std::optional<std::string> current_name() const;
    [[nodiscard]] bool operator==(const KeyboardLayouts&) const = default;
};

/// Everything a backend reports, as of one moment. A backend publishes it whole, so a reader never
/// sees the workspaces of one snapshot with the windows of another.
struct Lists {
    std::vector<Workspace> workspaces;
    std::vector<Window> windows;
    KeyboardLayouts keyboard_layouts;
    /// The binding mode or submap; none for the default.
    std::optional<std::string> mode;
    /// Niri's overview is open.
    bool overview = false;

    [[nodiscard]] bool operator==(const Lists&) const = default;
};

/// The lists a backend fills, outliving the runtimes that read them.
class Items {
public:
    /// Calls `on_change` after each snapshot, in place of the previous listener. The one listener
    /// is `svc.compositor`'s, made once per process, which fans changes out to every runtime.
    void listen(std::function<void()> on_change) { notifier_.listen(std::move(on_change)); }

    /// Replaces the lists with a complete snapshot and tells the listener.
    void publish(Lists lists);
    /// Tells the listener the lists, or what gates them, may have changed.
    void changed() const { notifier_.notify(); }

    [[nodiscard]] const Lists& lists() const noexcept { return lists_; }

private:
    Lists lists_;
    Notifier notifier_;
};

} // namespace lunebar::services::compositor
