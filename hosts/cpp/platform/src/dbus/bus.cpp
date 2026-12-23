#include "lunebar/platform/dbus/bus.hpp"

#include "lunebar/platform/gio_call.hpp"

#include <format>

namespace lunebar::platform::dbus {

namespace {

core::Task<Connection> at_address(core::Scheduler& scheduler, std::string address,
                                  std::stop_token stop) {
    const auto flags = Gio::DBus::ConnectionFlags::AUTHENTICATION_CLIENT |
                       Gio::DBus::ConnectionFlags::MESSAGE_BUS_CONNECTION;
    co_return co_await gio_call(
        scheduler, kTimeout, std::move(stop),
        [address, flags](const Gio::SlotAsyncReady& slot,
                         const Glib::RefPtr<Gio::Cancellable>& cancel) {
            Gio::DBus::Connection::create_for_address(address, slot, cancel, flags);
        },
        [](const Glib::RefPtr<Gio::AsyncResult>& result) {
            return Gio::DBus::Connection::create_for_address_finish(result);
        });
}

} // namespace

// A lazy coroutine keeps `this` and what it is given by reference, so `connect` hands it a copy.
core::Task<Connection> Bus::connect(core::Scheduler& scheduler, std::stop_token stop) const {
    return connect_to(*this, scheduler, std::move(stop));
}

core::Task<Connection> Bus::connect_to(Bus bus, core::Scheduler& scheduler, std::stop_token stop) {
    if (const auto* const given = std::get_if<Connection>(&bus.where_)) {
        co_return *given;
    }
    try {
        if (const auto* const address = std::get_if<Address>(&bus.where_)) {
            co_return co_await at_address(scheduler, address->text, std::move(stop));
        }
        const auto type = std::get<Gio::DBus::BusType>(bus.where_);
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
            throw core::Error::timed_out(std::format("no answer from the {} bus", bus.describe()));
        }
        throw;
    }
}

std::string_view Bus::describe() const {
    if (const auto* const type = std::get_if<Gio::DBus::BusType>(&where_)) {
        return *type == Gio::DBus::BusType::SYSTEM ? "system" : "session";
    }
    return std::holds_alternative<Address>(where_) ? "private" : "given";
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
