#pragma once

#include "lunebar/core/primitives.hpp"
#include "lunebar/core/repeating_timer.hpp"
#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/core/thread_pool.hpp"
#include "lunebar/platform/dbus/bus.hpp"
#include "lunebar/platform/dbus/names.hpp"
#include "lunebar/platform/dbus/proxy_set.hpp"
#include "lunebar/platform/dbus/watched_proxy.hpp"
#include "lunebar/services/network/model.hpp"
#include "lunebar/services/network/rates.hpp"
#include "lunebar/services/network/snapshot.hpp"
#include "lunebar/services/network/waits.hpp"

#include <array>
#include <chrono>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>

namespace lunebar::services::network {

/// The NetworkManager backend, on GIO's proxies. NetworkManager's name is watched from the start,
/// for `available`. While followed it keeps a proxy for NetworkManager and one for its settings,
/// and reconciles the rest on every change: the model built from the cached properties says which
/// devices, active connections, IPv4 configs, access points and profiles to follow, and what the
/// snapshot is. The networks feed adds every access point and a scan every 10 s; the rates feed
/// reads the primary link's counters each second. Stopping drops every proxy and keeps the
/// snapshot.
class NetworkManager final : public Backend, public std::enable_shared_from_this<NetworkManager> {
public:
    /// How long a request waits for the model to load.
    static constexpr std::chrono::milliseconds kReadyWithin{5000};
    static constexpr std::chrono::milliseconds kScanEvery{10'000};
    static constexpr std::chrono::milliseconds kRatesEvery{1000};

    [[nodiscard]] static std::shared_ptr<NetworkManager>
    make(core::Scheduler& scheduler, core::ThreadPool& pool, platform::dbus::Bus bus,
         std::filesystem::path counters = "/sys/class/net");
    ~NetworkManager() override;

    void listen(std::function<void()> on_change) override {
        notifier_.listen(std::move(on_change));
    }
    void follow(const Follow& follow) override;
    [[nodiscard]] Snapshot snapshot() const override { return snapshot_; }
    [[nodiscard]] Write send(Request request) override;

    /// Whether the first round has loaded: both roots, every object asked for, and every
    /// profile's settings, so a request sees the devices and profiles there are.
    [[nodiscard]] bool loaded() const;
    /// Whether the backend is followed, and the roots (for tests that check they are freed).
    [[nodiscard]] bool following() const noexcept { return session_ != nullptr; }
    [[nodiscard]] platform::dbus::Proxy root_proxy() const;
    [[nodiscard]] platform::dbus::Proxy settings_proxy() const;
    /// Whether a refresh is queued on an idle.
    [[nodiscard]] bool refresh_queued() const noexcept { return refresh_queued_; }
    /// Queues one reconcile, as a change does.
    void refresh();
    /// The model the cached properties make.
    [[nodiscard]] Model model() const;

private:
    /// What exists only while followed: dropping it drops the proxies, timers and readings,
    /// abandons the roots being made, and fails the requests waiting at its gate or for an
    /// outcome.
    struct Session {
        explicit Session(core::Scheduler& scheduler)
            : ready(std::make_shared<core::ReadyGate>()), waits(scheduler) {}
        ~Session();
        Session(const Session&) = delete;
        Session& operator=(const Session&) = delete;

        std::optional<platform::dbus::WatchedProxy> root;
        std::optional<platform::dbus::WatchedProxy> settings_root;
        /// Making the two roots, and reading the profiles' settings.
        core::TaskScope opening;
        core::TaskScope fetching;
        /// Scans the feed asks for, whose refusals are ignored.
        core::TaskScope scanning;
        /// Open once the model is loaded: requests wait for it.
        std::shared_ptr<core::ReadyGate> ready;
        Waits waits;
        core::RepeatingTimer scan_timer;
        /// The networks feed started and hasn't scanned yet.
        bool first_scan = false;
        core::RepeatingTimer rates_timer;
        /// The counters being read, until the reading ends.
        std::unique_ptr<core::TaskScope> counting;
    };

    /// One kind of object per interface.
    struct Kinds {
        std::shared_ptr<platform::dbus::ProxySet> devices;
        std::shared_ptr<platform::dbus::ProxySet> wireless;
        std::shared_ptr<platform::dbus::ProxySet> active;
        std::shared_ptr<platform::dbus::ProxySet> ip4;
        std::shared_ptr<platform::dbus::ProxySet> access_points;
        std::shared_ptr<platform::dbus::ProxySet> profiles;

        [[nodiscard]] std::array<const std::shared_ptr<platform::dbus::ProxySet>*, 6> all() const {
            return {&devices, &wireless, &active, &ip4, &access_points, &profiles};
        }
    };

    NetworkManager(core::Scheduler& scheduler, core::ThreadPool& pool, platform::dbus::Bus bus,
                   std::filesystem::path counters)
        : scheduler_(scheduler), pool_(pool), bus_(std::move(bus)), counters_(std::move(counters)) {
    }

    // Lifecycle (networkmanager.cpp).
    void watch_name();
    void start();
    void stop();
    void connected(platform::dbus::WatchedProxy proxy, bool is_root);
    static core::Task<void> open_root(std::stop_token stop, std::weak_ptr<NetworkManager> weak,
                                      core::Scheduler* scheduler, platform::dbus::Bus bus,
                                      bool is_root);
    [[nodiscard]] platform::dbus::WatchedProxy profile_hook(const std::string& path,
                                                            platform::dbus::WatchedProxy watched);

    // The model, followed objects and published snapshot (reconcile.cpp).
    void reconcile();
    void sync(const Model& model);
    void publish(const Model& model);
    [[nodiscard]] std::set<std::string> profile_paths() const;
    void fetch_settings(const std::string& path, const platform::dbus::Proxy& proxy);
    static core::Task<void> read_settings(std::stop_token stop, std::weak_ptr<NetworkManager> weak,
                                          core::Scheduler* scheduler, std::string path,
                                          platform::dbus::Proxy proxy);
    void settings_read(const std::string& path, std::optional<Settings> settings);

    // The scanning and rates feeds (polling.cpp).
    void follow_networks(bool on);
    void scan_if_due();
    void request_scans();
    void follow_rates(bool on);
    void count_rates();
    void set_rates(std::optional<std::pair<double, double>> rates);
    static core::Task<void> ask_for_scan(std::stop_token stop, core::Scheduler* scheduler,
                                         platform::dbus::Proxy device);
    static core::Task<void> read_rates(std::stop_token stop, std::weak_ptr<NetworkManager> weak,
                                       core::Scheduler* scheduler, core::ThreadPool* pool,
                                       std::filesystem::path root, std::string device);
    void counted(const std::string& device, const std::optional<Counters>& counters);

    // What a request asks of NetworkManager (requests.cpp).
    /// The root proxy, or "NetworkManager isn't running".
    [[nodiscard]] static platform::dbus::Proxy root_of(const std::weak_ptr<NetworkManager>& weak);
    static core::Task<void> run(std::weak_ptr<NetworkManager> weak, core::Scheduler* scheduler,
                                std::shared_ptr<core::ReadyGate> ready, Request request);
    static core::Task<void> set_wifi(std::weak_ptr<NetworkManager> weak, core::Scheduler* scheduler,
                                     bool on);
    static core::Task<void> scan(std::weak_ptr<NetworkManager> weak, core::Scheduler* scheduler);
    static core::Task<void> join(std::weak_ptr<NetworkManager> weak, core::Scheduler* scheduler,
                                 std::string ssid, std::optional<std::string> password);
    static core::Task<void> forget(std::weak_ptr<NetworkManager> weak, core::Scheduler* scheduler,
                                   std::string ssid);
    static core::Task<void> deactivate(std::weak_ptr<NetworkManager> weak,
                                       core::Scheduler* scheduler, std::string active);
    static core::Task<void> activate(std::weak_ptr<NetworkManager> weak, core::Scheduler* scheduler,
                                     std::string uuid);
    static core::Task<void> deactivate_profile(std::weak_ptr<NetworkManager> weak,
                                               core::Scheduler* scheduler, std::string uuid);
    static core::Task<void> wait_for(std::weak_ptr<NetworkManager> weak, Until until);

    core::Scheduler& scheduler_;
    core::ThreadPool& pool_;
    platform::dbus::Bus bus_;
    std::filesystem::path counters_;
    platform::dbus::NameWatch watch_;
    Kinds kinds_;
    std::unique_ptr<Session> session_;
    Follow follow_;
    /// Each profile's settings, by path, from `GetSettings`; none for one that can't be read.
    std::map<std::string, std::optional<Settings>> settings_;
    Snapshot snapshot_;
    Rates rates_;
    Notifier notifier_;
    bool refresh_queued_ = false;
    core::ScopedTimer refresh_idle_;
};

} // namespace lunebar::services::network
