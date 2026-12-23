#pragma once

// An item's dbusmenu (com.canonical.dbusmenu): its entries, read when a dropdown opens, and clicks
// sent back. Apps fill menus lazily: `AboutToShow` asks them to, and when it says the layout needs
// an update, the read waits for their `LayoutUpdated` (briefly; some never send it). Apps that
// don't implement `AboutToShow` or the `opened` event are read as they are.

#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/core/thread_pool.hpp"
#include "lunebar/platform/dbus/bus.hpp"
#include "lunebar/services/tray/snapshot.hpp"

#include <chrono>
#include <filesystem>
#include <stop_token>
#include <string>
#include <vector>

namespace lunebar::services::tray {

/// How long a read waits for an app to fill its menu after `AboutToShow`.
inline constexpr std::chrono::milliseconds kFillWait{300};

/// Where a menu lives.
struct MenuAt {
    platform::dbus::Connection connection;
    std::string name;
    std::string path;
};

/// The entries under `parent`, after letting the app fill them. Icons the entries bring are
/// written to `folder` on the pool.
[[nodiscard]] core::Task<std::vector<MenuEntry>>
menu_entries(core::Scheduler& scheduler, core::ThreadPool& pool, MenuAt at, int parent,
             std::filesystem::path folder, std::stop_token stop);

/// Tells the app the entry was clicked.
[[nodiscard]] core::Task<void> click_menu_entry(core::Scheduler& scheduler, MenuAt at, int entry,
                                                std::stop_token stop);

} // namespace lunebar::services::tray
