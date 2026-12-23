#pragma once

#include "lunebar/core/apps.hpp"

#include <giomm/appinfomonitor.h>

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
    void launch(std::string_view id, std::optional<std::string_view> action) override;
};

/// Calls `on_change` when GIO sees desktop files change, until it is destroyed.
class AppChangeWatcher {
public:
    explicit AppChangeWatcher(std::function<void()> on_change);
    ~AppChangeWatcher();

    AppChangeWatcher(const AppChangeWatcher&) = delete;
    AppChangeWatcher& operator=(const AppChangeWatcher&) = delete;

private:
    Glib::RefPtr<Gio::AppInfoMonitor> monitor_;
    sigc::connection connection_;
};

} // namespace lunebar::platform
