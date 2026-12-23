#include "lunebar/platform/gio_apps.hpp"

#include "lunebar/core/error.hpp"

#include <giomm/desktopappinfo.h>

#include <format>
#include <functional>
#include <memory>

namespace lunebar::platform {

namespace {

std::optional<core::AppEntry> entry_of(const Glib::RefPtr<Gio::DesktopAppInfo>& info) {
    std::string id = info->get_id();
    if (id.empty()) {
        return std::nullopt;
    }
    if (id.ends_with(".desktop")) {
        id.resize(id.size() - std::string_view(".desktop").size());
    }
    core::AppEntry entry{.id = std::move(id),
                         .name = info->get_name(),
                         .icon = std::nullopt,
                         .wm_class = std::nullopt,
                         .actions = {}};
    // The key itself: a GIcon's serialization of a themed icon is not a plain name.
    if (const std::string icon = info->get_string("Icon"); !icon.empty()) {
        entry.icon = icon;
    }
    if (const std::string wm_class = info->get_startup_wm_class(); !wm_class.empty()) {
        entry.wm_class = wm_class;
    }
    for (const auto& action : info->list_actions()) {
        entry.actions.emplace_back(action, info->get_action_name(action));
    }
    return entry;
}

} // namespace

std::vector<core::AppEntry> GioAppSource::read() {
    std::vector<core::AppEntry> entries;
    for (const auto& info : Gio::AppInfo::get_all()) {
        if (const auto desktop = std::dynamic_pointer_cast<Gio::DesktopAppInfo>(info)) {
            if (auto entry = entry_of(desktop)) {
                entries.push_back(std::move(*entry));
            }
        }
    }
    return entries;
}

void GioAppLauncher::launch(std::string_view id, std::optional<std::string_view> action) {
    const auto info = Gio::DesktopAppInfo::create(std::format("{}.desktop", id));
    if (!info) {
        throw core::Error::failed(std::format("no app '{}'", id));
    }
    const auto context = context_ ? context_() : Glib::RefPtr<Gio::AppLaunchContext>();
    if (!action) {
        try {
            if (!info->launch(std::vector<Glib::RefPtr<Gio::File>>{}, context)) {
                throw core::Error::failed(std::format("{} did not start", id));
            }
        } catch (const Glib::Error& error) {
            throw core::Error::failed(error.what());
        }
        return;
    }
    // GIO only warns about an unknown action.
    const auto actions = info->list_actions();
    if (!std::ranges::contains(actions, Glib::ustring(std::string(*action)))) {
        throw core::Error::failed(std::format("{} has no action '{}'", id, *action));
    }
    info->launch_action(std::string(*action), context);
}

AppChangeWatcher::AppChangeWatcher(std::move_only_function<void()> on_change)
    : monitor_(Gio::AppInfoMonitor::get()),
      // A sigc slot is copied, which `on_change` cannot be.
      connection_(monitor_->signal_changed().connect(
          [shared = std::make_shared<std::move_only_function<void()>>(std::move(on_change))] {
              (*shared)();
          })) {
}

AppChangeWatcher::~AppChangeWatcher() {
    connection_.disconnect();
}

} // namespace lunebar::platform
