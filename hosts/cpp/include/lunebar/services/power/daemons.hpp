#pragma once

#include "lunebar/core/primitives.hpp"
#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/platform/dbus/bus.hpp"
#include "lunebar/platform/dbus/names.hpp"
#include "lunebar/platform/dbus/watched_proxy.hpp"
#include "lunebar/services/power/snapshot.hpp"

#include <functional>
#include <memory>
#include <optional>

namespace lunebar::services::power {

/// The D-Bus power backend: logind's name watched from the start, and while followed, a session:
/// logind's permissions asked once and a proxy for power-profiles-daemon on gio's cached
/// properties. A profile set before the proxy is ready waits at the session's gate, up to the call
/// timeout. Stopping drops the session, which ends what it was doing and fails what waited, and
/// keeps the profile fields. Staying awake is the idle inhibitor's, followed or not.
class Daemons final : public Backend, public std::enable_shared_from_this<Daemons> {
public:
    /// Makes what holds the session awake, given what to call when it changes by itself.
    using MakeAwake = std::function<std::shared_ptr<StayAwake>(std::function<void()> changed)>;

    [[nodiscard]] static std::shared_ptr<Daemons>
    make(core::Scheduler& scheduler, const platform::dbus::Bus& bus, const MakeAwake& awake);

    void listen(std::function<void()> on_change) override {
        notifier_.listen(std::move(on_change));
    }
    void follow(const bool& follow) override;
    [[nodiscard]] Snapshot snapshot() const override;

    Write set_profile(std::string profile) override;
    void stay_awake(bool on) override;
    Write act(Action action) override;

private:
    /// What exists only while followed.
    struct Session {
        /// Open once the proxy is made.
        core::ReadyGate gate;
        std::optional<platform::dbus::WatchedProxy> proxy;
        /// Asking logind, and making the proxy.
        core::TaskScope tasks;
    };

    Daemons(core::Scheduler& scheduler, platform::dbus::Bus bus)
        : scheduler_(scheduler), bus_(std::move(bus)) {}

    void start();
    void stop();
    void connected(platform::dbus::WatchedProxy proxy);
    void refresh();

    static core::Task<void> open_profiles(std::stop_token stop, std::weak_ptr<Daemons> weak,
                                          core::Scheduler* scheduler, platform::dbus::Bus bus);
    static core::Task<void> ask_logind(std::stop_token stop, std::weak_ptr<Daemons> weak,
                                       core::Scheduler* scheduler, platform::dbus::Bus bus);
    static Write write_profile(core::Scheduler* scheduler, std::shared_ptr<Session> session,
                               std::string profile);

    core::Scheduler& scheduler_;
    platform::dbus::Bus bus_;
    platform::dbus::NameWatch watch_;
    std::shared_ptr<Session> session_;
    Snapshot snapshot_;
    std::shared_ptr<StayAwake> inhibitor_;
    Notifier notifier_;
};

} // namespace lunebar::services::power
