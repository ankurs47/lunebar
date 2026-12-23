#pragma once

#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/platform/dbus/bus.hpp"
#include "lunebar/platform/dbus/proxy_set.hpp"
#include "lunebar/platform/dbus/watched_proxy.hpp"
#include "lunebar/services/battery/snapshot.hpp"

#include <memory>
#include <optional>
#include <set>
#include <string>

namespace lunebar::services::battery {

/// The UPower backend. While followed it holds a proxy for UPower (`OnBattery`, devices coming
/// and going) and a set of its devices, the display device among them. When UPower goes the
/// display device is gone and the others are dropped; when it comes back they are listed again.
/// Stopping drops every proxy and keeps the snapshot.
class UPower final : public Backend, public std::enable_shared_from_this<UPower> {
public:
    [[nodiscard]] static std::shared_ptr<UPower> make(core::Scheduler& scheduler,
                                                      platform::dbus::Bus bus);

    void listen(std::function<void()> on_change) override {
        notifier_.listen(std::move(on_change));
    }
    void follow(const bool& follow) override;
    [[nodiscard]] Snapshot snapshot() const override { return snapshot_; }

    /// Whether the root proxy and every device's are made, and none is being: tests wait for it.
    [[nodiscard]] bool ready() const;
    /// The device proxies, for tests that check they are freed.
    [[nodiscard]] const std::shared_ptr<platform::dbus::ProxySet>& devices() const noexcept {
        return devices_;
    }
    [[nodiscard]] platform::dbus::Proxy root_proxy() const;

private:
    /// What exists only while followed.
    struct Session {
        std::optional<platform::dbus::WatchedProxy> root;
        /// The paths UPower listed or announced, besides the display device.
        std::set<std::string> listed;
        /// Devices UPower removed since they were last added.
        std::set<std::string> removed;
        /// Making the root proxy, and asking for the device list (another owner abandons it).
        core::TaskScope opening;
        std::unique_ptr<core::TaskScope> listing;
    };

    UPower(core::Scheduler& scheduler, platform::dbus::Bus bus)
        : scheduler_(scheduler), bus_(std::move(bus)) {}

    void start();
    void stop();
    void connected(platform::dbus::WatchedProxy proxy);
    void owner_changed(bool owned);
    void signal(std::string_view signal, const Glib::VariantContainerBase& parameters);
    void list_devices();
    void add_listed(const std::vector<Glib::DBusObjectPathString>& paths);
    void follow_devices();
    void refresh();
    [[nodiscard]] std::optional<Device> device(const std::string& id) const;

    static core::Task<void> open_root(std::stop_token stop, std::weak_ptr<UPower> weak,
                                      core::Scheduler* scheduler, platform::dbus::Bus bus);
    static core::Task<void> ask_for_devices(std::stop_token stop, std::weak_ptr<UPower> weak,
                                            core::Scheduler* scheduler,
                                            platform::dbus::Connection connection);

    core::Scheduler& scheduler_;
    platform::dbus::Bus bus_;
    std::shared_ptr<platform::dbus::ProxySet> devices_;
    std::unique_ptr<Session> session_;
    Snapshot snapshot_;
    Notifier notifier_;
};

} // namespace lunebar::services::battery
