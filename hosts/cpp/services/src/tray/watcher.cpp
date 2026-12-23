#include "lunebar/services/tray/watcher.hpp"

#include "lunebar/core/log.hpp"

#include <giomm/dbusutils.h>

#include <algorithm>

namespace lunebar::services::tray {

namespace {

constexpr std::string_view kTarget = "tray";
constexpr std::string_view kXml = R"(<node>
  <interface name="org.kde.StatusNotifierWatcher">
    <method name="RegisterStatusNotifierItem"><arg name="service" type="s" direction="in"/></method>
    <method name="RegisterStatusNotifierHost"><arg name="service" type="s" direction="in"/></method>
    <property name="RegisteredStatusNotifierItems" type="as" access="read"/>
    <property name="IsStatusNotifierHostRegistered" type="b" access="read"/>
    <property name="ProtocolVersion" type="i" access="read"/>
    <signal name="StatusNotifierItemRegistered"><arg type="s"/></signal>
    <signal name="StatusNotifierItemUnregistered"><arg type="s"/></signal>
    <signal name="StatusNotifierHostRegistered"/>
    <signal name="StatusNotifierHostUnregistered"/>
  </interface>
</node>)";

Glib::VariantContainerBase one_text(const std::string& text) {
    return Glib::VariantContainerBase::create_tuple(Glib::Variant<Glib::ustring>::create(text));
}

Glib::VariantContainerBase none() {
    return Glib::VariantContainerBase::create_tuple(std::vector<Glib::VariantBase>{});
}

std::string text_of(const Glib::VariantContainerBase& parameters) {
    if (parameters.get_n_children() != 1 || parameters.get_type_string() != "(s)") {
        return {};
    }
    return Glib::VariantBase::cast_dynamic<Glib::Variant<Glib::ustring>>(parameters.get_child(0))
        .get()
        .raw();
}

} // namespace

Watcher::Watcher(core::Scheduler& scheduler, platform::dbus::Connection connection)
    : scheduler_(scheduler), connection_(std::move(connection)) {
    try {
        object_ = std::make_unique<platform::dbus::ExportedObject>(
            connection_, std::string(kWatcherPath), kXml,
            [this](std::string_view sender, std::string_view method,
                   const Glib::VariantContainerBase& parameters,
                   const auto& invocation) { called(sender, method, parameters, invocation); },
            [this](std::string_view name) { return property(name); });
    } catch (const Glib::Error& error) {
        core::log_warn(kTarget, "can't export the watcher: {}", error.what());
        return;
    }
    owner_.emplace(connection_, kWatcherName, [this](bool held) {
        owns_name_ = held;
        if (held) {
            core::log_debug(kTarget, "running the StatusNotifierWatcher");
        } else {
            // Lost, or never had: another watcher runs. Its registrations are its own.
            forget_all();
        }
    });
}

Watcher::~Watcher() {
    *alive_ = false;
    forget_all();
    // Gives up the name before the object it points to goes.
    owner_.reset();
    object_.reset();
}

void Watcher::called(std::string_view sender, std::string_view method,
                     const Glib::VariantContainerBase& parameters,
                     const platform::dbus::ExportedObject::Invocation& invocation) {
    const auto arg = text_of(parameters);
    if (method == "RegisterStatusNotifierItem") {
        register_item(sender, arg);
    } else if (method == "RegisterStatusNotifierHost") {
        register_host(sender);
    }
    invocation->return_value(none());
}

Glib::VariantBase Watcher::property(std::string_view name) const {
    if (name == "RegisteredStatusNotifierItems") {
        const auto ids = registry_.ids();
        return Glib::Variant<std::vector<Glib::ustring>>::create(
            std::vector<Glib::ustring>(ids.begin(), ids.end()));
    }
    if (name == "IsStatusNotifierHostRegistered") {
        return Glib::Variant<bool>::create(!hosts_.empty());
    }
    return Glib::Variant<gint32>::create(0);
}

void Watcher::register_item(std::string_view sender, std::string_view arg) {
    const auto address = parse_registration(sender, arg);
    if (!address) {
        core::log_debug(kTarget, "ignored the registration '{}' from {}", arg, sender);
        return;
    }
    const auto id = id_of(*address);
    if (registry_.add(id, address->name)) {
        watch(address->name);
    }
    // Announced again when registered again: hosts read the item afresh.
    emit("StatusNotifierItemRegistered", one_text(id));
}

void Watcher::register_host(std::string_view sender) {
    const std::string name(sender);
    if (!Gio::DBus::is_name(name)) {
        core::log_debug(kTarget, "ignored a host registration from '{}'", sender);
        return;
    }
    if (std::ranges::find(hosts_, name) != hosts_.end()) {
        return;
    }
    hosts_.push_back(name);
    watch(name);
    emit("StatusNotifierHostRegistered", none());
}

// Follows `name`'s owner, once per name: its items and its host go with it.
void Watcher::watch(const std::string& name) {
    if (watches_.contains(name)) {
        return;
    }
    watches_.emplace(name,
                     platform::dbus::NameWatch(connection_, name,
                                               [this, name](std::optional<std::string_view> owner) {
                                                   if (!owner) {
                                                       vanished(name);
                                                   }
                                               }));
}

void Watcher::vanished(const std::string& name) {
    // Dropped from outside the watch's own report.
    scheduler_.post([this, alive = std::weak_ptr<bool>(alive_), name] {
        if (!alive.lock()) {
            return;
        }
        watches_.erase(name);
        for (const auto& id : registry_.remove_name(name)) {
            emit("StatusNotifierItemUnregistered", one_text(id));
        }
        if (std::erase(hosts_, name) != 0) {
            emit("StatusNotifierHostUnregistered", none());
        }
    });
}

void Watcher::forget_all() {
    watches_.clear();
    registry_ = Registry();
    hosts_.clear();
}

void Watcher::emit(const std::string& signal, const Glib::VariantContainerBase& parameters) const {
    if (object_) {
        object_->emit(signal, parameters);
    }
}

} // namespace lunebar::services::tray
