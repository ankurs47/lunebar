#include "lunebar/services/tray/item_read.hpp"

#include "lunebar/core/error.hpp"
#include "lunebar/platform/dbus/call.hpp"

#include <algorithm>
#include <vector>

namespace lunebar::services::tray {

namespace {

using platform::dbus::CallMode;
using platform::dbus::Object;
using platform::dbus::Properties;

constexpr std::string_view kProperties = "org.freedesktop.DBus.Properties";

// The properties a host reads, for apps whose `GetAll` fails.
constexpr std::array<std::string_view, 11> kRead = {"Id",
                                                    "Title",
                                                    "Status",
                                                    "IconName",
                                                    "IconPixmap",
                                                    "IconThemePath",
                                                    "AttentionIconName",
                                                    "AttentionIconPixmap",
                                                    "ToolTip",
                                                    "Menu",
                                                    "ItemIsMenu"};

// Asking further can't help: the app doesn't answer in time, or it or its object is gone.
bool ends_reading(const core::Error& error) {
    return error.kind() == core::ErrorKind::TimedOut || error.kind() == core::ErrorKind::Missing;
}

Glib::VariantContainerBase texts(std::string_view first, std::string_view second = {}) {
    std::vector<Glib::VariantBase> values = {
        Glib::Variant<Glib::ustring>::create(std::string(first))};
    if (!second.empty()) {
        values.push_back(Glib::Variant<Glib::ustring>::create(std::string(second)));
    }
    return Glib::VariantContainerBase::create_tuple(values);
}

core::Task<Properties> get_all(core::Scheduler& scheduler, platform::dbus::Connection connection,
                               std::string name, std::string path, std::string_view iface,
                               std::stop_token stop) {
    const auto reply = co_await platform::dbus::call(
        scheduler, std::move(connection),
        Object{.name = std::move(name), .path = std::move(path), .iface = std::string(kProperties)},
        "GetAll", texts(iface), CallMode::NoAutoStart, std::move(stop));
    Properties properties;
    // A malformed reply is as good as none.
    if (reply.get_type_string() != "(a{sv})") {
        co_return properties;
    }
    const auto all =
        Glib::VariantBase::cast_dynamic<Glib::Variant<std::map<Glib::ustring, Glib::VariantBase>>>(
            reply.get_child(0))
            .get();
    for (const auto& [key, value] : all) {
        properties.emplace(key.raw(), platform::dbus::unboxed(value));
    }
    co_return properties;
}

core::Task<Properties> one_by_one(core::Scheduler& scheduler, platform::dbus::Connection connection,
                                  std::string name, std::string path, std::string_view iface,
                                  std::stop_token stop) {
    Properties properties;
    for (const auto property : kRead) {
        try {
            const auto reply = co_await platform::dbus::call(
                scheduler, connection,
                Object{.name = name, .path = path, .iface = std::string(kProperties)}, "Get",
                texts(iface, property), CallMode::NoAutoStart, stop);
            if (reply.get_type_string() == "(v)") {
                properties.emplace(std::string(property),
                                   platform::dbus::unboxed(reply.get_child(0)));
            }
        } catch (const core::Error& error) {
            if (error.kind() == core::ErrorKind::Cancelled) {
                throw;
            }
            // Deliberately gone even for an app that only lacks `Id`: the first property, and one
            // the spec requires. Once one was read the object is there: only the app going ends it.
            if (ends_reading(error)) {
                if (properties.empty()) {
                    throw;
                }
                break;
            }
        }
    }
    co_return properties;
}

} // namespace

core::Task<ItemRead> read_item(core::Scheduler& scheduler, platform::dbus::Connection connection,
                               std::string name, std::string path,
                               std::optional<std::string_view> known, std::stop_token stop) {
    std::vector<std::string_view> order;
    if (known) {
        order.push_back(*known);
    }
    for (const auto iface : kItemInterfaces) {
        if (iface != known) {
            order.push_back(iface);
        }
    }
    std::string last = "no item";
    for (const auto iface : order) {
        try {
            auto properties = co_await get_all(scheduler, connection, name, path, iface, stop);
            if (!properties.empty()) {
                co_return ItemRead{.iface = iface, .properties = std::move(properties)};
            }
            last = "no " + std::string(iface);
        } catch (const core::Error& error) {
            if (error.kind() == core::ErrorKind::Cancelled || ends_reading(error)) {
                throw;
            }
            last = error.what();
        }
    }
    for (const auto iface : order) {
        auto properties = co_await one_by_one(scheduler, connection, name, path, iface, stop);
        if (!properties.empty()) {
            co_return ItemRead{.iface = iface, .properties = std::move(properties)};
        }
    }
    throw core::Error::failed(last);
}

} // namespace lunebar::services::tray
