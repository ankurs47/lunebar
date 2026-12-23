#pragma once

#include "lunebar/core/apps.hpp"

#include <giomm/appinfomonitor.h>
#include <giomm/applaunchcontext.h>

#include <functional>

namespace lunebar::platform {

/// The desktop entries GIO knows, across every `XDG_DATA_DIRS` (Flatpak's exports included).
class GioAppSource final : public core::AppSource {
public:
    [[nodiscard]] std::vector<core::AppEntry> read() override;
};

/// Starts a desktop entry or one of its actions through GIO.
class GioAppLauncher final : public core::AppLauncher {
public:
    /// Makes the context an app starts in. On Wayland the display's own context asks the
    /// compositor for an activation token, so the app's window gets focus; `platform` has no
    /// display, so the layer that has one passes it. None: GIO's plain context.
    using ContextFactory = std::move_only_function<Glib::RefPtr<Gio::AppLaunchContext>()>;

    explicit GioAppLauncher(ContextFactory context = {}) : context_(std::move(context)) {}

    void launch(std::string_view id, std::optional<std::string_view> action) override;

private:
    ContextFactory context_;
};

/// Calls `on_change` when GIO sees desktop files change, until it is destroyed.
class AppChangeWatcher {
public:
    explicit AppChangeWatcher(std::move_only_function<void()> on_change);
    ~AppChangeWatcher();

    AppChangeWatcher(const AppChangeWatcher&) = delete;
    AppChangeWatcher& operator=(const AppChangeWatcher&) = delete;

private:
    // Before `connection_`: the slot calls it, and is disconnected before it goes.
    std::move_only_function<void()> on_change_;
    Glib::RefPtr<Gio::AppInfoMonitor> monitor_;
    sigc::connection connection_;
};

} // namespace lunebar::platform
