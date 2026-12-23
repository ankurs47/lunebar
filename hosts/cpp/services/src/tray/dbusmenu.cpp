#include "lunebar/services/tray/dbusmenu.hpp"

#include "lunebar/core/async_op.hpp"
#include "lunebar/core/error.hpp"
#include "lunebar/core/log.hpp"
#include "lunebar/platform/dbus/call.hpp"
#include "lunebar/platform/dbus/signals.hpp"
#include "lunebar/services/tray/layout.hpp"

#include <chrono>
#include <functional>
#include <memory>
#include <utility>

namespace lunebar::services::tray {

namespace {

using platform::dbus::CallMode;
using platform::dbus::Object;

constexpr std::string_view kInterface = "com.canonical.dbusmenu";
constexpr std::string_view kTarget = "tray";

Object object_of(const MenuAt& at) {
    return {.name = at.name, .path = at.path, .iface = std::string(kInterface)};
}

// Seconds since the epoch, which some apps want as the event's time.
std::uint32_t timestamp() {
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(now).count();
    return static_cast<std::uint32_t>(seconds);
}

core::Task<void> send_event(core::Scheduler& scheduler, MenuAt at, int entry, std::string event,
                            std::stop_token stop) {
    const auto data = Glib::Variant<Glib::VariantBase>::create(Glib::Variant<gint32>::create(0));
    const auto parameters = Glib::VariantContainerBase::create_tuple(
        {Glib::Variant<gint32>::create(entry), Glib::Variant<Glib::ustring>::create(event), data,
         Glib::Variant<guint32>::create(timestamp())});
    [[maybe_unused]] const auto reply =
        co_await platform::dbus::call(scheduler, at.connection, object_of(at), "Event", parameters,
                                      CallMode::NoAutoStart, std::move(stop));
}

// Whether the app said its layout was updated, and who waits for it.
struct Updates {
    bool updated = false;
    std::function<void()> wake;
};

core::Task<void> wait_updated(core::Scheduler& scheduler, std::shared_ptr<Updates> updates,
                              std::stop_token stop) {
    co_await core::await_callback<void>(
        scheduler, std::move(stop),
        [updates](const core::Completion<void>& done) -> std::move_only_function<void()> {
            if (updates->updated) {
                done.set_done();
            } else {
                updates->wake = [done] { done.set_done(); };
            }
            return [updates] { updates->wake = nullptr; };
        });
}

// What the app answers `AboutToShow` with: whether its layout needs an update. Errors are
// ignored: not every app has the method.
core::Task<bool> ask_about_to_show(core::Scheduler& scheduler, MenuAt at, int parent,
                                   std::stop_token stop) {
    try {
        const auto reply = co_await platform::dbus::call(
            scheduler, at.connection, object_of(at), "AboutToShow",
            Glib::VariantContainerBase::create_tuple(Glib::Variant<gint32>::create(parent)),
            CallMode::NoAutoStart, std::move(stop));
        co_return reply.get_type_string() == "(b)" &&
            Glib::VariantBase::cast_dynamic<Glib::Variant<bool>>(reply.get_child(0)).get();
    } catch (const core::Error& error) {
        if (error.kind() == core::ErrorKind::Cancelled) {
            throw;
        }
        co_return false;
    }
}

// `AboutToShow`, then `LayoutUpdated` if the app says it'll update.
core::Task<void> about_to_show(core::Scheduler& scheduler, MenuAt at, int parent,
                               std::stop_token stop) {
    const auto updates = std::make_shared<Updates>();
    // Heard before asking, so an update that comes with the answer is not missed.
    const platform::dbus::SignalSubscription subscription(
        at.connection,
        {.sender = at.name,
         .iface = std::string(kInterface),
         .member = "LayoutUpdated",
         .path = at.path},
        [updates](const std::string&, const Glib::VariantContainerBase&) {
            updates->updated = true;
            if (updates->wake) {
                updates->wake();
            }
        });
    if (!co_await ask_about_to_show(scheduler, at, parent, stop) || updates->updated) {
        co_return;
    }
    try {
        co_await core::within(scheduler, kFillWait, stop,
                              [&scheduler, updates](std::stop_token inner) {
                                  return wait_updated(scheduler, updates, std::move(inner));
                              });
    } catch (const core::Error& error) {
        if (error.kind() != core::ErrorKind::TimedOut) {
            throw;
        }
        core::log_debug(kTarget, "{} didn't update its menu in time", at.name);
    }
}

} // namespace

core::Task<std::vector<MenuEntry>> menu_entries(core::Scheduler& scheduler, core::ThreadPool& pool,
                                                MenuAt at, int parent, std::filesystem::path folder,
                                                std::stop_token stop) {
    try {
        co_await send_event(scheduler, at, parent, "opened", stop);
    } catch (const core::Error& error) {
        if (error.kind() == core::ErrorKind::Cancelled) {
            throw;
        }
    }
    co_await about_to_show(scheduler, at, parent, stop);
    const auto reply = co_await platform::dbus::call(
        scheduler, at.connection, object_of(at), "GetLayout",
        Glib::VariantContainerBase::create_tuple(
            {Glib::Variant<gint32>::create(parent), Glib::Variant<gint32>::create(-1),
             Glib::Variant<std::vector<Glib::ustring>>::create({})}),
        CallMode::NoAutoStart, stop);
    if (reply.get_type_string() != "(u(ia{sv}av))") {
        throw core::Error::failed("a malformed layout");
    }
    const auto node = reply.get_child(1);
    co_return co_await pool.run(scheduler, std::move(stop), [node, folder = std::move(folder)] {
        return layout_children(node, folder);
    });
}

core::Task<void> click_menu_entry(core::Scheduler& scheduler, MenuAt at, int entry,
                                  std::stop_token stop) {
    co_await send_event(scheduler, std::move(at), entry, "clicked", std::move(stop));
}

} // namespace lunebar::services::tray
