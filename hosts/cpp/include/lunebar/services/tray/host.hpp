#pragma once

// The real tray backend: a StatusNotifierHost on the session bus. It runs the watcher (which waits
// in line while another one runs), owns a host name, and registers with whichever watcher owns the
// name, again each time its owner changes. Items come from the watcher's list and its signals; each
// is followed by an `ItemProxy`. The same app listed twice (by unique and by well-known name) shows
// once.

#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/core/thread_pool.hpp"
#include "lunebar/platform/dbus/bus.hpp"
#include "lunebar/platform/dbus/names.hpp"
#include "lunebar/platform/dbus/signals.hpp"
#include "lunebar/services/source.hpp"
#include "lunebar/services/tray/backend.hpp"
#include "lunebar/services/tray/item_proxy.hpp"
#include "lunebar/services/tray/watcher.hpp"

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace lunebar::services::tray {

/// Where the host puts the icons it writes.
struct IconFolders {
    /// What `clear_stale_icons` goes through.
    std::filesystem::path root;
    /// This bar's own, under `root`.
    std::filesystem::path folder;
};

class Host final : public Backend, public std::enable_shared_from_this<Host> {
public:
    /// A host of the tray on `bus`, which it joins once followed. `in_theme` says whether the icon
    /// theme has a name (always false without a display); it runs on the main thread.
    [[nodiscard]] static std::shared_ptr<Host>
    make(core::Scheduler& scheduler, core::ThreadPool& pool, platform::dbus::Bus bus,
         IconFolders icons, std::function<bool(const std::string& name)> in_theme);
    ~Host() override;

    void listen(std::function<void()> on_change) override {
        notifier_.listen(std::move(on_change));
    }
    /// The host joins the bus while followed: apps registered with it lose their items when it
    /// stops, so the service follows for good.
    void follow(const Follow& follow) override;
    [[nodiscard]] Snapshot snapshot() const override;
    [[nodiscard]] core::Task<void> send(Request request) override;
    [[nodiscard]] core::Task<bool> activate(std::string item) override;
    [[nodiscard]] core::Task<std::vector<MenuEntry>> menu(std::string item, int parent) override;

    /// Whether the watcher owns its name, for tests.
    [[nodiscard]] bool runs_watcher() const { return session_ && session_->watcher->owns_name(); }

private:
    /// What exists only while followed.
    struct Session {
        platform::dbus::Connection connection;
        std::unique_ptr<Watcher> watcher;
        std::string host_name;
        std::optional<platform::dbus::NameOwner> host_owner;
        std::optional<platform::dbus::NameWatch> watcher_watch;
        platform::dbus::SignalSubscription signals;
        std::shared_ptr<const ItemEnvironment> environment;
        /// In order of registration.
        std::vector<std::unique_ptr<ItemProxy>> items;
        /// Registering with the watcher and listing its items; the next watcher owner, or none,
        /// abandons it.
        std::unique_ptr<core::TaskScope> registering = std::make_unique<core::TaskScope>();
        std::stop_source stop;
        bool registered = false;
    };

    Host(core::Scheduler& scheduler, core::ThreadPool& pool, platform::dbus::Bus bus,
         IconFolders icons, std::function<bool(const std::string&)> in_theme)
        : scheduler_(scheduler), pool_(pool), bus_(std::move(bus)), icons_(std::move(icons)),
          in_theme_(std::move(in_theme)) {}

    void connect();
    void stop();
    void start(const platform::dbus::Connection& connection);
    void follow_watcher();
    void watcher_vanished();
    void register_with_watcher();
    void add(const std::string& id);
    void remove(const std::string& id);
    [[nodiscard]] ItemHooks hooks();
    [[nodiscard]] ItemProxy* proxy(std::string_view id) const;
    static core::Task<void> connect_task(std::stop_token stop, std::weak_ptr<Host> weak,
                                         core::Scheduler* scheduler, core::ThreadPool* pool,
                                         platform::dbus::Bus bus, std::filesystem::path root);
    static core::Task<void> register_task(std::stop_token stop, std::weak_ptr<Host> weak,
                                          core::Scheduler* scheduler,
                                          platform::dbus::Connection connection,
                                          std::string host_name);

    core::Scheduler& scheduler_;
    core::ThreadPool& pool_;
    platform::dbus::Bus bus_;
    IconFolders icons_;
    std::function<bool(const std::string&)> in_theme_;
    Notifier notifier_;
    bool following_ = false;
    std::unique_ptr<Session> session_;
    /// Connecting to the bus, which `follow(false)` abandons.
    std::unique_ptr<core::TaskScope> connecting_;
};

} // namespace lunebar::services::tray
