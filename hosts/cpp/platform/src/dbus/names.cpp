#include "lunebar/platform/dbus/names.hpp"

#include "lunebar/core/log.hpp"
#include "lunebar/platform/dbus/call.hpp"

#include <giomm/dbusownname.h>
#include <giomm/dbuswatchname.h>

#include <utility>

namespace lunebar::platform::dbus {

struct NameWatch::Watching {
    unsigned id = 0;
};

namespace {

constexpr auto kDaemon = "org.freedesktop.DBus";
constexpr auto kDaemonPath = "/org/freedesktop/DBus";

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

struct NamespaceWatch::State {
    std::string prefix;
    Changed changed;
    std::function<void()> listed;

    // Under the namespace: its own name, or one below it.
    [[nodiscard]] bool covers(std::string_view name) const {
        return name == prefix || (name.starts_with(prefix) && name.size() > prefix.size() &&
                                  name[prefix.size()] == '.');
    }
};

core::Task<void> NamespaceWatch::list(std::stop_token stop, std::weak_ptr<State> weak,
                                      core::Scheduler* scheduler, Connection connection) {
    std::vector<std::string> names;
    try {
        const auto reply =
            co_await call(*scheduler, std::move(connection),
                          {.name = kDaemon, .path = kDaemonPath, .iface = kDaemon}, "ListNames",
                          Glib::VariantContainerBase(), CallMode::NoAutoStart, stop);
        Glib::Variant<std::vector<Glib::ustring>> all;
        reply.get_child(all, 0);
        for (const auto& name : all.get()) {
            names.push_back(name.raw());
        }
    } catch (const core::Error& error) {
        if (stop.stop_requested()) {
            co_return;
        }
        core::log_debug("dbus", "can't list the bus names: {}", error.what());
    }
    const auto state = weak.lock();
    if (!state) {
        co_return;
    }
    for (const auto& name : names) {
        if (state->covers(name)) {
            state->changed(name, false, true);
        }
    }
    state->listed();
}

NamespaceWatch::NamespaceWatch(core::Scheduler& scheduler, Connection connection,
                               std::string prefix, Changed changed, std::function<void()> listed)
    : connection_(std::move(connection)),
      state_(std::make_shared<State>(State{.prefix = std::move(prefix),
                                           .changed = std::move(changed),
                                           .listed = std::move(listed)})) {
    // Before the listing, so a name that comes while it is out is not missed.
    subscription_ = connection_->signal_subscribe(
        [weak = std::weak_ptr(state_)](
            const Connection&, const Glib::ustring&, const Glib::ustring&, const Glib::ustring&,
            const Glib::ustring&, const Glib::VariantContainerBase& parameters) {
            const auto state = weak.lock();
            if (!state || parameters.get_n_children() != 3) {
                return;
            }
            Glib::Variant<Glib::ustring> name;
            Glib::Variant<Glib::ustring> before;
            Glib::Variant<Glib::ustring> after;
            parameters.get_child(name, 0);
            parameters.get_child(before, 1);
            parameters.get_child(after, 2);
            state->changed(name.get().raw(), !before.get().empty(), !after.get().empty());
        },
        kDaemon, kDaemon, "NameOwnerChanged", kDaemonPath, state_->prefix,
        Gio::DBus::SignalFlags::MATCH_ARG0_NAMESPACE);
    listing_.spawn(list, std::weak_ptr(state_), &scheduler, connection_);
}

NamespaceWatch::~NamespaceWatch() {
    connection_->signal_unsubscribe(subscription_);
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
