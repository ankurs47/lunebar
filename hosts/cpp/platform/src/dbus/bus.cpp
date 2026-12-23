#include "lunebar/platform/dbus/bus.hpp"

#include "lunebar/platform/gio_call.hpp"

#include <format>

namespace lunebar::platform::dbus {

core::Task<Connection> Bus::connect(core::Scheduler& scheduler, std::stop_token stop) const {
    if (const auto* const given = std::get_if<Connection>(&where_)) {
        co_return *given;
    }
    const auto type = std::get<Gio::DBus::BusType>(where_);
    try {
        co_return co_await gio_call(
            scheduler, kTimeout, std::move(stop),
            [type](const Gio::SlotAsyncReady& slot, const Glib::RefPtr<Gio::Cancellable>& cancel) {
                Gio::DBus::Connection::get(type, slot, cancel);
            },
            [](const Glib::RefPtr<Gio::AsyncResult>& result) {
                return Gio::DBus::Connection::get_finish(result);
            });
    } catch (const core::Error& error) {
        if (error.kind() == core::ErrorKind::TimedOut) {
            throw core::Error::timed_out(std::format("no answer from the {} bus", describe()));
        }
        throw;
    }
}

std::string_view Bus::describe() const {
    if (const auto* const type = std::get_if<Gio::DBus::BusType>(&where_)) {
        return *type == Gio::DBus::BusType::SYSTEM ? "system" : "session";
    }
    return "given";
}

std::expected<Bus, std::string> Buses::bus(std::string_view name) const {
    if (name != "system" && name != "session") {
        return std::unexpected(std::format("no bus named {}", name));
    }
    if (private_) {
        return Bus::given(private_);
    }
    return name == "system" ? Bus::system() : Bus::session();
}

} // namespace lunebar::platform::dbus
