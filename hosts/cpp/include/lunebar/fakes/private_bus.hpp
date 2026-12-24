#pragma once

#include "lunebar/platform/dbus/bus.hpp"
#include "lunebar/platform/dbus/names.hpp"

#include <giomm/dbusconnection.h>
#include <giomm/dbusinterfacevtable.h>
#include <giomm/subprocess.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace lunebar::fakes {

inline constexpr auto kName = "org.lunebar.Test";
inline constexpr auto kPath = "/org/lunebar/Test";
/// Where its `ObjectManager` is: `kPath` is the one object under it.
inline constexpr auto kManagerPath = "/org/lunebar";

/// A `dbus-daemon` of its own, which stands in for the system and the session bus. None where
/// there is no `dbus-daemon`: the test skips.
class PrivateBus {
public:
    [[nodiscard]] static std::optional<PrivateBus> start();
    ~PrivateBus();

    PrivateBus(PrivateBus&&) noexcept = default;
    PrivateBus& operator=(PrivateBus&&) noexcept = default;
    PrivateBus(const PrivateBus&) = delete;
    PrivateBus& operator=(const PrivateBus&) = delete;

    /// A new connection to it.
    [[nodiscard]] platform::dbus::Connection connect() const;

private:
    PrivateBus(Glib::RefPtr<Gio::Subprocess> daemon, std::string address)
        : daemon_(std::move(daemon)), address_(std::move(address)) {}

    Glib::RefPtr<Gio::Subprocess> daemon_;
    std::string address_;
};

/// `org.lunebar.Test` at `kPath`: `Add(i, i) -> i`, `Pair(s) -> (s, u)`, `Emit(s)` (sends `Ping`),
/// `Fail()`, the writable property `Count` (u) and the read-only `Name` (s).
class FakeService {
public:
    explicit FakeService(platform::dbus::Connection connection);
    ~FakeService();

    FakeService(const FakeService&) = delete;
    FakeService& operator=(const FakeService&) = delete;

    /// Takes the bus name, or lets it go.
    void own_name(bool owned);
    /// Sets `Count` and tells whoever listens that it changed.
    void set_count(std::uint32_t count);
    /// What `Name` reads as from now on (a notification daemon's name, `test` until then).
    void set_server(std::string name) { *server_ = std::move(name); }

    [[nodiscard]] const platform::dbus::Connection& connection() const { return connection_; }

private:
    platform::dbus::Connection connection_;
    std::unique_ptr<Gio::DBus::InterfaceVTable> vtable_;
    std::unique_ptr<Gio::DBus::InterfaceVTable> manager_vtable_;
    unsigned registration_ = 0;
    unsigned manager_registration_ = 0;
    std::shared_ptr<std::uint32_t> count_ = std::make_shared<std::uint32_t>(0);
    std::shared_ptr<std::string> server_ = std::make_shared<std::string>("test");
    std::optional<platform::dbus::NameOwner> name_;
};

} // namespace lunebar::fakes
