#include "lunebar/services/power/logind.hpp"

#include "lunebar/core/log.hpp"
#include "lunebar/platform/dbus/call.hpp"
#include "lunebar/platform/dbus/logind.hpp"

namespace lunebar::services::power::logind {

namespace dbus = platform::dbus;

namespace {

core::Task<bool> allowed(core::Scheduler* scheduler, dbus::Connection connection,
                         std::string method, std::stop_token stop) {
    try {
        const auto reply =
            co_await dbus::call(*scheduler, std::move(connection), dbus::logind::manager(), method,
                                {}, dbus::CallMode::NoAutoStart, stop);
        if (reply.get_type_string() != "(s)") {
            co_return false;
        }
        Glib::Variant<Glib::ustring> answer;
        reply.get_child(answer, 0);
        co_return permits(answer.get().raw());
    } catch (const core::Error& error) {
        // Unfollowing cancels the call; that is no news.
        if (!stop.stop_requested()) {
            core::log_warn("power", "can't ask logind {}: {}", method, error.what());
        }
        co_return false;
    }
}

std::string_view method_of(Action action) noexcept {
    switch (action) {
    case Action::Lock:
        return "Lock";
    case Action::Suspend:
        return "Suspend";
    case Action::Hibernate:
        return "Hibernate";
    case Action::Reboot:
        return "Reboot";
    case Action::PowerOff:
        return "PowerOff";
    }
    return "";
}

Write run(core::Scheduler* scheduler, dbus::Bus bus, Action action) {
    const auto connection = co_await bus.connect(*scheduler, {});
    if (action == Action::Lock) {
        (void)co_await dbus::call(*scheduler, connection, dbus::logind::session(), "Lock", {},
                                  dbus::CallMode::Interactive, {});
        co_return;
    }
    const auto interactive =
        Glib::VariantContainerBase::create_tuple(Glib::Variant<bool>::create(true));
    (void)co_await dbus::call(*scheduler, connection, dbus::logind::manager(),
                              std::string(method_of(action)), interactive,
                              dbus::CallMode::Interactive, {});
}

} // namespace

core::Task<Can> can(core::Scheduler& scheduler, dbus::Bus bus, std::stop_token stop) {
    dbus::Connection connection;
    try {
        connection = co_await bus.connect(scheduler, stop);
    } catch (const core::Error&) {
        co_return Can{};
    }
    const auto ask = [&](std::string method) {
        return allowed(&scheduler, connection, std::move(method), stop);
    };
    Can can;
    can.suspend = co_await ask("CanSuspend");
    can.hibernate = co_await ask("CanHibernate");
    can.reboot = co_await ask("CanReboot");
    can.power_off = co_await ask("CanPowerOff");
    co_return can;
}

Write act(core::Scheduler& scheduler, dbus::Bus bus, Action action) {
    return run(&scheduler, std::move(bus), action);
}

} // namespace lunebar::services::power::logind
