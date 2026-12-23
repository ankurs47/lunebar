#pragma once

#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/task.hpp"

#include <giomm/dbusconnection.h>
#include <glibmm/refptr.h>

#include <chrono>
#include <expected>
#include <stop_token>
#include <string>
#include <string_view>
#include <variant>

namespace lunebar::platform::dbus {

/// How long a bus connection, a proxy or a call may take.
inline constexpr std::chrono::milliseconds kTimeout{5000};

using Connection = Glib::RefPtr<Gio::DBus::Connection>;

/// A bus to talk to: the system or session bus, or a connection already made (tests', and the
/// private bus that stands in for both).
class Bus {
public:
    [[nodiscard]] static Bus system() { return Bus(Gio::DBus::BusType::SYSTEM); }
    [[nodiscard]] static Bus session() { return Bus(Gio::DBus::BusType::SESSION); }
    [[nodiscard]] static Bus given(Connection connection) { return Bus(std::move(connection)); }
    /// The bus a daemon listens at (a D-Bus address such as `unix:path=...`).
    [[nodiscard]] static Bus at(std::string address) { return Bus(Address{std::move(address)}); }

    /// Connects; "no answer from the system bus" after `kTimeout`, a `Cancelled` error on `stop`.
    [[nodiscard]] core::Task<Connection> connect(core::Scheduler& scheduler,
                                                 std::stop_token stop) const;

    [[nodiscard]] std::string_view describe() const;

private:
    [[nodiscard]] static core::Task<Connection> connect_to(Bus bus, core::Scheduler& scheduler,
                                                           std::stop_token stop);

    struct Address {
        std::string text;
    };

    explicit Bus(Gio::DBus::BusType type) : where_(type) {}
    explicit Bus(Connection connection) : where_(std::move(connection)) {}
    explicit Bus(Address address) : where_(std::move(address)) {}

    std::variant<Gio::DBus::BusType, Connection, Address> where_;
};

/// The buses `dbus_*` may name: "system" and "session", both the private bus under test.
class Buses {
public:
    /// What replaces both buses from now on.
    void use_private(Connection connection) { private_ = std::move(connection); }

    /// "no bus named x" for any other name.
    [[nodiscard]] std::expected<Bus, std::string> bus(std::string_view name) const;

private:
    Connection private_;
};

} // namespace lunebar::platform::dbus
