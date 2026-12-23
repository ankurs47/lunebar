#pragma once

#include "lunebar/core/primitives.hpp"
#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/platform/dbus/bus.hpp"
#include "lunebar/platform/dbus/call.hpp"
#include "lunebar/platform/dbus/objects.hpp"
#include "lunebar/services/bluetooth/snapshot.hpp"

#include <chrono>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>

namespace lunebar::services::bluetooth {

/// The BlueZ backend: while followed, an `ObjectManager` client for `org.bluez`, which lists the
/// adapters and devices as they come and go and caches their properties; each change rebuilds the
/// snapshot from it. The client never starts BlueZ, and follows it when it starts or stops later.
/// While discovery is held and the adapter is on, the backend keeps a discovery session of its own
/// (BlueZ counts them per client); powering off ends it, so powering on starts it again. Stopping
/// ends the session, drops the client and keeps the snapshot.
class Bluez final : public Backend, public std::enable_shared_from_this<Bluez> {
public:
    /// How long a request waits for the client.
    static constexpr std::chrono::milliseconds kReadyWithin{5000};
    /// Connecting, disconnecting and pairing wait up to a minute: a profile may take a while to
    /// come up, and a pairing may wait on a code entered elsewhere (an agent such as blueman's;
    /// Lunebar registers none).
    static constexpr std::chrono::milliseconds kLongCall{60'000};

    [[nodiscard]] static std::shared_ptr<Bluez> make(core::Scheduler& scheduler,
                                                     platform::dbus::Bus bus);
    ~Bluez() override;

    void listen(std::function<void()> on_change) override {
        notifier_.listen(std::move(on_change));
    }
    void follow(const Follow& follow) override;
    [[nodiscard]] Snapshot snapshot() const override { return snapshot_; }
    [[nodiscard]] Write send(Request request) override;

    [[nodiscard]] bool following() const noexcept { return session_ != nullptr; }
    /// Whether the client is made.
    [[nodiscard]] bool connected() const noexcept;
    /// The client, for tests that check it is freed.
    [[nodiscard]] Glib::RefPtr<Gio::DBus::ObjectManagerClient> client() const;

private:
    /// What exists only while followed: dropping it drops the client, abandons the one being made
    /// and fails the requests waiting for it.
    struct Session {
        Session() : ready(std::make_shared<core::ReadyGate>()) {}
        ~Session();
        Session(const Session&) = delete;
        Session& operator=(const Session&) = delete;

        core::TaskScope opening;
        std::unique_ptr<platform::dbus::Objects> objects;
        platform::dbus::Json tree = platform::dbus::Json::object();
        /// Open once the client is made: requests wait for it.
        std::shared_ptr<core::ReadyGate> ready;
    };

    /// An address marked busy until it is destroyed.
    class Busy {
    public:
        Busy(std::weak_ptr<Bluez> bluez, std::string address);
        ~Busy();
        Busy(const Busy&) = delete;
        Busy& operator=(const Busy&) = delete;
        Busy(Busy&&) = delete;
        Busy& operator=(Busy&&) = delete;

    private:
        std::weak_ptr<Bluez> bluez_;
        std::string address_;
    };

    Bluez(core::Scheduler& scheduler, platform::dbus::Bus bus)
        : scheduler_(scheduler), bus_(std::move(bus)) {}

    // The session (bluez.cpp).
    void start();
    void stop();
    void opened(std::unique_ptr<platform::dbus::Objects> objects);
    void unreachable(const std::string& reason);
    void tree_changed(const platform::dbus::Json& tree);
    void refresh();
    void refresh_later();
    static core::Task<void> open(std::stop_token stop, std::weak_ptr<Bluez> weak,
                                 core::Scheduler* scheduler, platform::dbus::Bus bus);

    // Discovery (discovery.cpp).
    void keep_discovery(const std::optional<std::string>& adapter, bool powered);
    void call_adapter(const std::string& path, std::string method, bool start);
    static core::Task<void> adapter_call(std::stop_token stop, std::weak_ptr<Bluez> weak,
                                         core::Scheduler* scheduler,
                                         platform::dbus::Connection connection, std::string path,
                                         std::string method, bool start);

    // What a request asks of BlueZ (requests.cpp).
    static core::Task<void> run(std::weak_ptr<Bluez> weak, core::Scheduler* scheduler,
                                std::shared_ptr<core::ReadyGate> ready, Request request);
    static core::Task<void> call_device(std::weak_ptr<Bluez> weak, core::Scheduler* scheduler,
                                        std::string address, std::string method);
    static core::Task<void> pair(std::weak_ptr<Bluez> weak, core::Scheduler* scheduler,
                                 std::string address);
    static core::Task<void> forget(std::weak_ptr<Bluez> weak, core::Scheduler* scheduler,
                                   std::string address);
    static core::Task<void> set_powered(std::weak_ptr<Bluez> weak, core::Scheduler* scheduler,
                                        bool on);
    static core::Task<void> set_trusted(std::weak_ptr<Bluez> weak, core::Scheduler* scheduler,
                                        std::string address, bool on);
    /// The proxy for `iface` at `path`, or "no such device" and the like.
    [[nodiscard]] static platform::dbus::Proxy proxy_of(const std::weak_ptr<Bluez>& weak,
                                                        const std::string& path,
                                                        std::string_view iface,
                                                        const char* missing);
    [[nodiscard]] static std::string device_at(const std::weak_ptr<Bluez>& weak,
                                               const std::string& address);
    [[nodiscard]] static std::string adapter_at(const std::weak_ptr<Bluez>& weak);

    core::Scheduler& scheduler_;
    platform::dbus::Bus bus_;
    std::unique_ptr<Session> session_;
    Follow follow_;
    /// The adapter Lunebar's discovery session runs on.
    std::optional<std::string> discovering_on_;
    /// The addresses Lunebar is connecting, disconnecting or pairing, with how many calls each.
    std::map<std::string, int, std::less<>> busy_;
    Snapshot snapshot_;
    Notifier notifier_;
    /// The calls on adapters, which outlive a session: stopping ends discovery after it.
    core::TaskScope calls_;
};

} // namespace lunebar::services::bluetooth
