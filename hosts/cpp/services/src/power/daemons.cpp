#include "lunebar/services/power/daemons.hpp"

#include "lunebar/core/log.hpp"
#include "lunebar/platform/dbus/call.hpp"
#include "lunebar/platform/dbus/logind.hpp"
#include "lunebar/platform/dbus/properties.hpp"
#include "lunebar/services/power/logind.hpp"
#include "lunebar/services/power/profiles.hpp"

namespace lunebar::services::power {

namespace dbus = platform::dbus;

namespace {

dbus::Object profiles_object() {
    return {.name = "org.freedesktop.UPower.PowerProfiles",
            .path = "/org/freedesktop/UPower/PowerProfiles",
            .iface = "org.freedesktop.UPower.PowerProfiles"};
}

} // namespace

std::shared_ptr<Daemons> Daemons::make(core::Scheduler& scheduler, const dbus::Bus& bus,
                                       const MakeAwake& awake) {
    const std::shared_ptr<Daemons> daemons(new Daemons(scheduler, bus));
    const std::weak_ptr<Daemons> weak = daemons;
    daemons->inhibitor_ = awake([weak] {
        if (const auto self = weak.lock()) {
            self->notifier_.notify();
        }
    });
    daemons->watch_ = dbus::NameWatch::on_bus(scheduler, bus, dbus::logind::kName,
                                              [weak](std::optional<std::string_view> owner) {
                                                  if (const auto self = weak.lock()) {
                                                      self->snapshot_.logind = owner.has_value();
                                                      self->notifier_.notify();
                                                  }
                                              });
    return daemons;
}

Snapshot Daemons::snapshot() const {
    auto snapshot = snapshot_;
    snapshot.stay_awake = inhibitor_->wanted();
    return snapshot;
}

void Daemons::follow(const bool& follow) {
    if (follow && !session_) {
        start();
    } else if (!follow && session_) {
        stop();
    }
}

void Daemons::start() {
    session_ = std::make_shared<Session>();
    session_->tasks.spawn(ask_logind, weak_from_this(), &scheduler_, bus_);
    session_->tasks.spawn(open_profiles, weak_from_this(), &scheduler_, bus_);
}

void Daemons::stop() {
    session_->proxy.reset();
    session_->tasks.request_stop();
    session_->gate.mark_failed(core::Error::failed("power-profiles-daemon isn't followed"));
    // A scope must not be freed from inside its own child: this may run in one.
    scheduler_.post([session = std::move(session_)] {});
}

core::Task<void> Daemons::ask_logind(std::stop_token stop, std::weak_ptr<Daemons> weak,
                                     core::Scheduler* scheduler, dbus::Bus bus) {
    const auto can = co_await logind::can(*scheduler, std::move(bus), stop);
    if (const auto self = weak.lock(); self && !stop.stop_requested()) {
        self->snapshot_.can = can;
        self->notifier_.notify();
    }
}

core::Task<void> Daemons::open_profiles(std::stop_token stop, std::weak_ptr<Daemons> weak,
                                        core::Scheduler* scheduler, dbus::Bus bus) {
    dbus::Proxy proxy;
    try {
        proxy = co_await dbus::make_proxy(*scheduler, std::move(bus), profiles_object(), stop);
    } catch (const core::Error& error) {
        if (stop.stop_requested()) {
            co_return;
        }
        core::log_warn("power", "can't reach power-profiles-daemon: {}", error.what());
        if (const auto self = weak.lock(); self && self->session_) {
            self->session_->gate.mark_failed(
                core::Error::failed("power-profiles-daemon can't be reached"));
        }
        co_return;
    }
    if (const auto self = weak.lock(); self && !stop.stop_requested()) {
        self->connected(dbus::WatchedProxy(std::move(proxy)));
    }
}

void Daemons::connected(dbus::WatchedProxy proxy) {
    const std::weak_ptr<Daemons> weak = weak_from_this();
    session_->proxy.emplace(std::move(proxy).on_properties_changed(std::function<void()>([weak] {
        if (const auto self = weak.lock()) {
            self->refresh();
        }
    })));
    refresh();
    session_->gate.mark_ready();
}

void Daemons::refresh() {
    if (!session_ || !session_->proxy) {
        return;
    }
    auto found = profiles_of(dbus::cached_all(*session_->proxy->proxy()));
    snapshot_.profile = std::move(found.profile);
    snapshot_.profiles = std::move(found.profiles);
    snapshot_.degraded = std::move(found.degraded);
    notifier_.notify();
}

Write Daemons::set_profile(std::string profile) {
    return write_profile(&scheduler_, session_, std::move(profile));
}

Write Daemons::write_profile(core::Scheduler* scheduler, std::shared_ptr<Session> session,
                             std::string profile) {
    if (!session) {
        throw core::Error::failed("power-profiles-daemon isn't followed");
    }
    try {
        co_await session->gate.wait(*scheduler, dbus::kTimeout, {});
    } catch (const core::Error& error) {
        throw core::Error::failed(error.kind() == core::ErrorKind::TimedOut
                                      ? "power-profiles-daemon isn't available"
                                      : error.what());
    }
    const auto proxy = session->proxy ? session->proxy->proxy() : dbus::Proxy();
    if (!proxy || proxy->get_name_owner().empty()) {
        throw core::Error::failed("power-profiles-daemon isn't running");
    }
    co_await dbus::set_property(*scheduler, proxy, "ActiveProfile",
                                Glib::Variant<Glib::ustring>::create(profile), {});
}

void Daemons::stay_awake(bool on) {
    inhibitor_->set(on);
    notifier_.notify();
}

Write Daemons::act(Action action) {
    return logind::act(scheduler_, bus_, action);
}

} // namespace lunebar::services::power
