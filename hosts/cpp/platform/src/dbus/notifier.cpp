#include "lunebar/platform/dbus/notifier.hpp"

#include "lunebar/core/error.hpp"
#include "lunebar/core/log.hpp"
#include "lunebar/platform/dbus/call.hpp"

#include <glib.h>
#include <glibmm/variant.h>

#include <algorithm>
#include <string>
#include <vector>

namespace lunebar::platform::dbus {

namespace {

Object notifications() {
    return {.name = "org.freedesktop.Notifications",
            .path = "/org/freedesktop/Notifications",
            .iface = "org.freedesktop.Notifications"};
}

// Whether the daemon renders markup in a body, which then needs escaping.
core::Task<bool> has_markup(core::Scheduler* scheduler, Connection connection,
                            std::stop_token stop) {
    const auto reply = co_await call(*scheduler, std::move(connection), notifications(),
                                     "GetCapabilities", {}, CallMode::Starting, std::move(stop));
    if (reply.get_type_string() != "(as)") {
        throw core::Error::failed("GetCapabilities answered something else");
    }
    Glib::Variant<std::vector<Glib::ustring>> capabilities;
    reply.get_child(capabilities, 0);
    const auto names = capabilities.get();
    co_return std::ranges::find(names, "body-markup") != names.end();
}

// `Notify("lunebar", replaces, "dialog-error", summary, body, [], {}, -1)`.
Glib::VariantContainerBase notify_arguments(std::uint32_t replaces, const std::string& summary,
                                            const std::string& body) {
    GVariant* const tuple = g_variant_new("(susssasa{sv}i)", "lunebar", replaces, "dialog-error",
                                          summary.c_str(), body.c_str(), nullptr, nullptr, -1);
    return Glib::VariantContainerBase(tuple, true);
}

core::Task<std::uint32_t> notify(core::Scheduler* scheduler, Bus bus, std::uint32_t replaces,
                                 std::string summary, std::string body, std::stop_token stop) {
    const auto connection = co_await bus.connect(*scheduler, stop);
    if (co_await has_markup(scheduler, connection, stop)) {
        const std::unique_ptr<gchar, decltype(&g_free)> escaped(
            g_markup_escape_text(body.c_str(), -1), &g_free);
        body = escaped.get();
    }
    const auto reply =
        co_await call(*scheduler, connection, notifications(), "Notify",
                      notify_arguments(replaces, summary, body), CallMode::Starting, stop);
    if (reply.get_type_string() != "(u)") {
        throw core::Error::failed("Notify answered something else");
    }
    Glib::Variant<std::uint32_t> id;
    reply.get_child(id, 0);
    co_return id.get();
}

core::Task<void> show_task(core::Scheduler* scheduler, Bus bus, std::uint32_t replaces,
                           std::string summary, std::string body, core::Notifier::Shown shown,
                           std::stop_token stop) {
    std::uint32_t id = 0;
    try {
        id = co_await notify(scheduler, std::move(bus), replaces, std::move(summary),
                             std::move(body), stop);
    } catch (const core::Error& error) {
        if (error.kind() == core::ErrorKind::Cancelled) {
            throw;
        }
        core::log_warn("config", "can't show a notification: {}", error.what());
    } catch (const std::exception& error) {
        // `shown` must come: the edit errors wait for it before they show anything again.
        core::log_warn("config", "can't show a notification: {}", error.what());
    }
    shown(id);
}

core::Task<void> close_task(core::Scheduler* scheduler, Bus bus, std::uint32_t id,
                            std::stop_token stop) {
    try {
        const auto connection = co_await bus.connect(*scheduler, stop);
        (void)co_await call(
            *scheduler, connection, notifications(), "CloseNotification",
            Glib::VariantContainerBase::create_tuple(Glib::Variant<std::uint32_t>::create(id)),
            CallMode::NoAutoStart, stop);
    } catch (const core::Error& error) {
        if (error.kind() == core::ErrorKind::Cancelled) {
            throw;
        }
        core::log_debug("config", "can't close notification {}: {}", id, error.what());
    }
}

} // namespace

void DesktopNotifier::show(std::uint32_t replaces, std::string_view summary, std::string_view body,
                           Shown shown) {
    tasks_.spawn(show_task(&scheduler_, bus_, replaces, std::string(summary), std::string(body),
                           std::move(shown), {}));
}

void DesktopNotifier::close(std::uint32_t id) {
    tasks_.spawn(close_task(&scheduler_, bus_, id, {}));
}

} // namespace lunebar::platform::dbus
