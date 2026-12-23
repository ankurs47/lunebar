#include "lunebar/services/tray/host.hpp"

#include "lunebar/core/error.hpp"
#include "lunebar/core/log.hpp"
#include "lunebar/platform/dbus/call.hpp"
#include "lunebar/services/tray/dbusmenu.hpp"
#include "lunebar/services/tray/icons.hpp"

#include <algorithm>
#include <atomic>
#include <format>
#include <unistd.h>

namespace lunebar::services::tray {

namespace {

using platform::dbus::CallMode;
using platform::dbus::Object;

constexpr std::string_view kTarget = "tray";
constexpr std::string_view kHostInterface = "org.kde.StatusNotifierHost";

Object watcher_object(std::string_view iface) {
    return {.name = std::string(kWatcherName),
            .path = std::string(kWatcherPath),
            .iface = std::string(iface)};
}

Glib::VariantContainerBase text(std::string_view value) {
    return Glib::VariantContainerBase::create_tuple(
        Glib::Variant<Glib::ustring>::create(std::string(value)));
}

Glib::VariantContainerBase two_ints(gint32 first, gint32 second) {
    return Glib::VariantContainerBase::create_tuple(
        {Glib::Variant<gint32>::create(first), Glib::Variant<gint32>::create(second)});
}

// Some watchers want the host to own a name of this form.
std::string next_host_name() {
    static std::atomic<unsigned> next{1};
    return std::format("{}-{}-{}", kHostInterface, getpid(), next.fetch_add(1));
}

// A request for an item that is not there fails when awaited, as the others do.
template <typename T> core::Task<T> item_gone() {
    throw core::Error::failed("the item is gone");
    if constexpr (!std::is_void_v<T>) {
        co_return T{};
    } else {
        co_return;
    }
}

// The ids a watcher lists, from its `RegisteredStatusNotifierItems`.
std::vector<std::string> listed_ids(const Glib::VariantContainerBase& reply) {
    std::vector<std::string> ids;
    if (reply.get_type_string() != "(v)") {
        return ids;
    }
    const auto value = platform::dbus::unboxed(reply.get_child(0));
    if (!value || !value.is_of_type(Glib::Variant<std::vector<Glib::ustring>>::variant_type())) {
        return ids;
    }
    for (const auto& id :
         Glib::VariantBase::cast_dynamic<Glib::Variant<std::vector<Glib::ustring>>>(value).get()) {
        ids.push_back(id.raw());
    }
    return ids;
}

core::Task<void> secondary_activate(core::Scheduler* scheduler, ItemTarget target,
                                    std::stop_token stop) {
    try {
        co_await call_item(*scheduler, target, "SecondaryActivate", two_ints(0, 0), stop);
        co_return;
    } catch (const core::Error& error) {
        if (error.kind() == core::ErrorKind::Cancelled) {
            throw;
        }
    }
    // Ayatana items have their own method for it.
    co_await call_item(*scheduler, std::move(target), "XAyatanaSecondaryActivate",
                       Glib::VariantContainerBase::create_tuple(Glib::Variant<guint32>::create(0)),
                       std::move(stop));
}

core::Task<void> scroll(core::Scheduler* scheduler, ItemTarget target, int delta, bool vertical,
                        std::stop_token stop) {
    const auto* const orientation = vertical ? "vertical" : "horizontal";
    co_await call_item(*scheduler, std::move(target), "Scroll",
                       Glib::VariantContainerBase::create_tuple(
                           {Glib::Variant<gint32>::create(delta),
                            Glib::Variant<Glib::ustring>::create(orientation)}),
                       std::move(stop));
}

core::Task<void> click(core::Scheduler* scheduler, std::optional<MenuAt> menu, int entry,
                       std::stop_token stop) {
    if (!menu) {
        throw core::Error::failed("it has no menu");
    }
    co_await click_menu_entry(*scheduler, std::move(*menu), entry, std::move(stop));
}

core::Task<std::vector<MenuEntry>> read_menu(core::Scheduler* scheduler, core::ThreadPool* pool,
                                             std::optional<MenuAt> menu, int parent,
                                             std::filesystem::path folder, std::stop_token stop) {
    if (!menu) {
        throw core::Error::failed("it has no menu");
    }
    co_return co_await menu_entries(*scheduler, *pool, std::move(*menu), parent, std::move(folder),
                                    std::move(stop));
}

} // namespace

std::shared_ptr<Host> Host::make(core::Scheduler& scheduler, core::ThreadPool& pool,
                                 platform::dbus::Bus bus, IconFolders icons,
                                 std::function<bool(const std::string&)> in_theme) {
    return std::shared_ptr<Host>(
        new Host(scheduler, pool, std::move(bus), std::move(icons), std::move(in_theme)));
}

Host::~Host() {
    if (following_) {
        stop();
    }
}

void Host::follow(const Follow& follow) {
    if (std::exchange(following_, follow) == follow) {
        return;
    }
    if (follow) {
        connect();
    } else {
        stop();
    }
}

// Clears what bars no longer running left, then joins the bus.
void Host::connect() {
    connecting_ = std::make_unique<core::TaskScope>();
    connecting_->spawn(connect_task, weak_from_this(), &scheduler_, &pool_, bus_, icons_.root);
}

core::Task<void> Host::connect_task(std::stop_token stop, std::weak_ptr<Host> weak,
                                    core::Scheduler* scheduler, core::ThreadPool* pool,
                                    platform::dbus::Bus bus, std::filesystem::path root) {
    try {
        co_await pool->run(*scheduler, stop,
                           [root = std::move(root)] { clear_stale_icons(root, process_runs); });
        auto connection = co_await bus.connect(*scheduler, stop);
        if (const auto host = weak.lock()) {
            host->start(connection);
        }
    } catch (const core::Error& error) {
        if (error.kind() != core::ErrorKind::Cancelled) {
            // Not retried: the service follows for good.
            core::log_warn(kTarget, "can't reach the session bus: {}", error.what());
        }
    }
}

// Leaves the bus: the watcher it ran, the host name and the items go with it.
void Host::stop() {
    if (connecting_) {
        connecting_->request_stop();
    }
    if (session_) {
        session_->stop.request_stop();
        session_->registering->request_stop();
    }
    // Not freed here: this may run from a task of these scopes.
    scheduler_.post([connecting = std::move(connecting_), session = std::move(session_)] {});
    notifier_.notify();
}

void Host::start(const platform::dbus::Connection& connection) {
    session_ = std::make_unique<Session>();
    session_->connection = connection;
    auto in_theme = in_theme_;
    if (!in_theme) {
        in_theme = [](const std::string&) { return false; };
    }
    session_->environment =
        std::make_shared<const ItemEnvironment>(ItemEnvironment{.scheduler = scheduler_,
                                                                .pool = pool_,
                                                                .connection = connection,
                                                                .folder = icons_.folder,
                                                                .in_theme = std::move(in_theme)});
    session_->watcher = std::make_unique<Watcher>(scheduler_, connection);
    session_->host_name = next_host_name();
    session_->host_owner.emplace(connection, session_->host_name, [](bool) {});
    session_->signals = platform::dbus::SignalSubscription(
        connection,
        {.sender = std::string(kWatcherName),
         .iface = std::string(kWatcherName),
         .member = {},
         .path = std::string(kWatcherPath)},
        [weak = weak_from_this()](const std::string& signal,
                                  const Glib::VariantContainerBase& parameters) {
            const auto host = weak.lock();
            if (!host || parameters.get_type_string() != "(s)") {
                return;
            }
            const auto id = Glib::VariantBase::cast_dynamic<Glib::Variant<Glib::ustring>>(
                                parameters.get_child(0))
                                .get()
                                .raw();
            if (signal == "StatusNotifierItemRegistered") {
                host->add(id);
            } else if (signal == "StatusNotifierItemUnregistered") {
                host->remove(id);
            }
        });
    follow_watcher();
}

void Host::follow_watcher() {
    session_->watcher_watch.emplace(
        session_->connection, kWatcherName,
        [weak = weak_from_this()](std::optional<std::string_view> owner) {
            const auto host = weak.lock();
            if (!host || !host->session_) {
                return;
            }
            if (owner) {
                host->register_with_watcher();
            } else {
                host->watcher_vanished();
            }
        });
}

// Apps register again with the next watcher, which lists them afresh.
void Host::watcher_vanished() {
    auto& session = *session_;
    session.registering->request_stop();
    scheduler_.post(
        [old = std::exchange(session.registering, std::make_unique<core::TaskScope>())] {});
    session.registered = false;
    session.items.clear();
    notifier_.notify();
}

// Registers as a host with the watcher that now owns the name, then lists its items. The list
// starts empty and its reply only adds: an app registering while the reply is on its way arrives
// by signal and must stay.
void Host::register_with_watcher() {
    auto& session = *session_;
    session.registering->request_stop();
    scheduler_.post(
        [old = std::exchange(session.registering, std::make_unique<core::TaskScope>())] {});
    session.items.clear();
    session.registering->spawn(register_task, weak_from_this(), &scheduler_, session.connection,
                               session.host_name);
}

core::Task<void> Host::register_task(std::stop_token stop, std::weak_ptr<Host> weak,
                                     core::Scheduler* scheduler,
                                     platform::dbus::Connection connection, std::string host_name) {
    std::optional<std::string> refused;
    try {
        [[maybe_unused]] const auto reply = co_await platform::dbus::call(
            *scheduler, connection, watcher_object(kWatcherName), "RegisterStatusNotifierHost",
            text(host_name), CallMode::NoAutoStart, stop);
    } catch (const core::Error& error) {
        if (error.kind() == core::ErrorKind::Cancelled) {
            co_return;
        }
        refused = error.what();
    }
    std::vector<std::string> ids;
    try {
        const auto reply = co_await platform::dbus::call(
            *scheduler, connection, watcher_object("org.freedesktop.DBus.Properties"), "Get",
            Glib::VariantContainerBase::create_tuple(
                {Glib::Variant<Glib::ustring>::create(std::string(kWatcherName)),
                 Glib::Variant<Glib::ustring>::create("RegisteredStatusNotifierItems")}),
            CallMode::NoAutoStart, stop);
        ids = listed_ids(reply);
    } catch (const core::Error& error) {
        if (error.kind() == core::ErrorKind::Cancelled) {
            co_return;
        }
    }
    const auto host = weak.lock();
    if (!host || !host->session_) {
        co_return;
    }
    if (refused) {
        core::log_warn(kTarget, "the watcher refused the host: {}", *refused);
    }
    host->session_->registered = !refused;
    for (const auto& id : ids) {
        host->add(id);
    }
    host->notifier_.notify();
}

// A new item, or one registered again (an app that recreated its object): read afresh.
void Host::add(const std::string& id) {
    if (!session_) {
        return;
    }
    if (auto* const known = proxy(id)) {
        known->read();
        return;
    }
    auto created = ItemProxy::make(session_->environment, id, hooks());
    if (!created) {
        core::log_debug(kTarget, "ignored the item '{}'", id);
        return;
    }
    session_->items.push_back(std::move(created));
}

void Host::remove(const std::string& id) {
    if (!session_) {
        return;
    }
    auto& items = session_->items;
    const auto removed = std::erase_if(items, [&](const auto& item) { return item->id() == id; });
    if (removed != 0) {
        notifier_.notify();
    }
}

ItemHooks Host::hooks() {
    return {.changed =
                [weak = weak_from_this()] {
                    if (const auto host = weak.lock()) {
                        host->notifier_.notify();
                    }
                },
            .gone =
                [weak = weak_from_this()](const std::string& id) {
                    if (const auto host = weak.lock()) {
                        host->remove(id);
                    }
                }};
}

ItemProxy* Host::proxy(std::string_view id) const {
    if (!session_) {
        return nullptr;
    }
    const auto found =
        std::ranges::find_if(session_->items, [&](const auto& item) { return item->id() == id; });
    return found == session_->items.end() ? nullptr : found->get();
}

// The items read so far, each app once: an item at the same owner and path as an earlier one is
// the same app registered twice.
Snapshot Host::snapshot() const {
    Snapshot snapshot;
    if (!session_) {
        return snapshot;
    }
    snapshot.available = session_->registered;
    std::vector<std::pair<std::string, std::string>> seen;
    for (const auto& proxy : session_->items) {
        auto key = std::pair(proxy->owner().value_or(proxy->address().name), proxy->address().path);
        if (std::ranges::find(seen, key) != seen.end() || !proxy->item()) {
            continue;
        }
        seen.push_back(std::move(key));
        snapshot.items.push_back(*proxy->item());
    }
    return snapshot;
}

core::Task<void> Host::send(Request request) {
    auto* const item = proxy(request.item);
    if (item == nullptr) {
        return item_gone<void>();
    }
    const auto stop = session_->stop.get_token();
    auto target = item->target();
    switch (request.type) {
    case Request::Type::Activate:
        return call_item(scheduler_, std::move(target), "Activate", two_ints(0, 0), stop);
    case Request::Type::SecondaryActivate:
        return secondary_activate(&scheduler_, std::move(target), stop);
    case Request::Type::Scroll:
        return scroll(&scheduler_, std::move(target), request.delta, request.vertical, stop);
    case Request::Type::ClickMenu:
        break;
    }
    std::optional<MenuAt> menu;
    if (const auto path = item->menu_path()) {
        menu =
            MenuAt{.connection = session_->connection, .name = item->address().name, .path = *path};
    }
    return click(&scheduler_, std::move(menu), request.entry, stop);
}

core::Task<bool> Host::activate(std::string item) {
    auto* const found = proxy(item);
    if (found == nullptr) {
        return item_gone<bool>();
    }
    return call_item_if_known(scheduler_, found->target(), "Activate", two_ints(0, 0),
                              session_->stop.get_token());
}

core::Task<std::vector<MenuEntry>> Host::menu(std::string item, int parent) {
    auto* const found = proxy(item);
    if (found == nullptr) {
        return item_gone<std::vector<MenuEntry>>();
    }
    std::optional<MenuAt> at;
    if (const auto path = found->menu_path()) {
        at = MenuAt{
            .connection = session_->connection, .name = found->address().name, .path = *path};
    }
    return read_menu(&scheduler_, &pool_, std::move(at), parent, icons_.folder,
                     session_->stop.get_token());
}

} // namespace lunebar::services::tray
