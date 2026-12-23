#include "lunebar/platform/dbus/names.hpp"

#include "lunebar/core/log.hpp"

#include <giomm/dbusownname.h>
#include <giomm/dbuswatchname.h>

#include <utility>

namespace lunebar::platform::dbus {

struct NameWatch::Watching {
    unsigned id = 0;
};

namespace {

unsigned watch_on(const Connection& connection, std::string_view name, NameWatch::Report report) {
    const auto shared = std::make_shared<NameWatch::Report>(std::move(report));
    return Gio::DBus::watch_name(
        connection, std::string(name),
        [shared](const Connection&, const Glib::ustring&, const Glib::ustring& owner) {
            (*shared)(std::string_view(owner.raw()));
        },
        [shared](const Connection&, const Glib::ustring&) { (*shared)(std::nullopt); });
}

core::Task<void> watch_when_connected(std::stop_token stop, std::weak_ptr<NameWatch::Watching> weak,
                                      core::Scheduler* scheduler, Bus bus, std::string name,
                                      NameWatch::Report report) {
    Connection connection;
    try {
        connection = co_await bus.connect(*scheduler, std::move(stop));
    } catch (const core::Error& error) {
        if (error.kind() == core::ErrorKind::Cancelled) {
            co_return;
        }
        core::log_debug("dbus", "no {} bus to watch {} on: {}", bus.describe(), name, error.what());
        // Not from here: the report may drop the watch, and with it the scope this runs in. Posted,
        // it is dropped too if the watch is gone by then.
        scheduler->post([weak, report = std::move(report)] {
            if (weak.lock()) {
                report(std::nullopt);
            }
        });
        co_return;
    }
    if (const auto watching = weak.lock()) {
        watching->id = watch_on(connection, name, std::move(report));
    }
}

} // namespace

NameWatch::NameWatch(const Connection& connection, std::string_view name, Report report)
    : watching_(std::make_shared<Watching>()) {
    watching_->id = watch_on(connection, name, std::move(report));
}

NameWatch NameWatch::on_bus(core::Scheduler& scheduler, const Bus& bus, std::string name,
                            Report report) {
    NameWatch watch;
    watch.watching_ = std::make_shared<Watching>();
    watch.connecting_ = std::make_unique<core::TaskScope>();
    watch.connecting_->spawn(watch_when_connected, std::weak_ptr<Watching>(watch.watching_),
                             &scheduler, bus, std::move(name), std::move(report));
    return watch;
}

void NameWatch::stop() noexcept {
    connecting_.reset();
    if (watching_ && watching_->id != 0) {
        Gio::DBus::unwatch_name(watching_->id);
    }
    watching_.reset();
}

NameWatch::~NameWatch() {
    stop();
}

NameWatch::NameWatch(NameWatch&& other) noexcept
    : watching_(std::move(other.watching_)), connecting_(std::move(other.connecting_)) {
}

NameWatch& NameWatch::operator=(NameWatch&& other) noexcept {
    if (this != &other) {
        stop();
        watching_ = std::move(other.watching_);
        connecting_ = std::move(other.connecting_);
    }
    return *this;
}

NameOwner::NameOwner(const Connection& connection, std::string_view name,
                     std::function<void(bool)> held) {
    const auto shared = std::make_shared<std::function<void(bool)>>(std::move(held));
    id_ = Gio::DBus::own_name(
        connection, std::string(name),
        [shared](const Connection&, const Glib::ustring&) { (*shared)(true); },
        [shared](const Connection&, const Glib::ustring&) { (*shared)(false); });
}

NameOwner::~NameOwner() {
    if (id_ != 0) {
        Gio::DBus::unown_name(id_);
    }
}

NameOwner::NameOwner(NameOwner&& other) noexcept : id_(std::exchange(other.id_, 0U)) {
}

NameOwner& NameOwner::operator=(NameOwner&& other) noexcept {
    if (this != &other) {
        if (id_ != 0) {
            Gio::DBus::unown_name(id_);
        }
        id_ = std::exchange(other.id_, 0U);
    }
    return *this;
}

} // namespace lunebar::platform::dbus
