#include "lunebar/services/tray/item_proxy.hpp"

#include "lunebar/core/error.hpp"
#include "lunebar/core/log.hpp"
#include "lunebar/platform/dbus/call.hpp"
#include "lunebar/services/tray/convert.hpp"
#include "lunebar/services/tray/icons.hpp"
#include "lunebar/services/tray/item_read.hpp"

#include <utility>

namespace lunebar::services::tray {

namespace {

constexpr std::string_view kTarget = "tray";

// Stops the scope and frees it once the loop is free of the tasks that may be running in it.
void retire(core::Scheduler& scheduler, std::unique_ptr<core::TaskScope> scope) {
    scope->request_stop();
    scheduler.post([scope = std::move(scope)] {});
}

} // namespace

std::unique_ptr<ItemProxy> ItemProxy::make(std::shared_ptr<const ItemEnvironment> environment,
                                           std::string id, ItemHooks hooks) {
    auto address = split_id(id);
    if (!address) {
        return nullptr;
    }
    std::unique_ptr<ItemProxy> proxy(new ItemProxy(std::move(environment), std::move(id),
                                                   std::move(*address), std::move(hooks)));
    proxy->follow();
    proxy->read();
    return proxy;
}

ItemProxy::ItemProxy(std::shared_ptr<const ItemEnvironment> environment, std::string id,
                     Address address, ItemHooks hooks)
    : environment_(std::move(environment)), id_(std::move(id)), address_(std::move(address)),
      hooks_(std::move(hooks)) {
}

ItemProxy::~ItemProxy() {
    // Not freed here: this may run from a task of the scope.
    retire(environment_->scheduler, std::move(reading_));
}

std::optional<std::string> ItemProxy::menu_path() const {
    return tray::menu_path(properties_);
}

ItemTarget ItemProxy::target() const {
    return {.connection = environment_->connection,
            .name = address_.name,
            .path = address_.path,
            .iface = std::string(iface_.value_or(kItemInterfaces[0]))};
}

// Any signal from the item's object, whichever interface: read again soon. And its bus name's
// owner, which the item's going follows.
void ItemProxy::follow() {
    signals_ = platform::dbus::SignalSubscription(
        environment_->connection,
        {.sender = address_.name, .iface = {}, .member = {}, .path = address_.path},
        [this](const std::string&, const Glib::VariantContainerBase&) { changed(); });
    watch_ = platform::dbus::NameWatch(environment_->connection, address_.name,
                                       [this](std::optional<std::string_view> owner) {
                                           if (owner) {
                                               owner_appeared(*owner);
                                           } else {
                                               owner_vanished();
                                           }
                                       });
}

void ItemProxy::owner_appeared(std::string_view owner) {
    grace_.reset();
    graced_ = false;
    owner_ = std::string(owner);
    hooks_.changed();
}

void ItemProxy::owner_vanished() {
    if (graced_) {
        return;
    }
    graced_ = true;
    auto& scheduler = environment_->scheduler;
    grace_ = core::ScopedTimer(scheduler, scheduler.after(kGrace, [this] { gone(); }));
}

// Told from the loop, once this call and the task it may be in are over: the host drops the item.
void ItemProxy::gone() const {
    environment_->scheduler.post([hooks = hooks_, id = id_] { hooks.gone(id); });
}

void ItemProxy::changed() {
    if (settling_) {
        return;
    }
    settling_ = true;
    auto& scheduler = environment_->scheduler;
    refresh_ = core::ScopedTimer(scheduler, scheduler.after(kSettle, [this] {
        settling_ = false;
        read();
    }));
}

void ItemProxy::read() {
    retire(environment_->scheduler, std::exchange(reading_, std::make_unique<core::TaskScope>()));
    reading_->spawn(read_task, this);
}

core::Task<void> ItemProxy::read_task(std::stop_token stop, ItemProxy* self) {
    const auto& environment = *self->environment_;
    ItemRead read;
    try {
        read = co_await read_item(environment.scheduler, environment.connection,
                                  self->address_.name, self->address_.path, self->iface_, stop);
    } catch (const core::Error& error) {
        if (error.kind() == core::ErrorKind::Cancelled) {
            co_return;
        }
        if (error.kind() == core::ErrorKind::TimedOut) {
            // A timeout may pass, so the item isn't gone.
            core::log_debug(kTarget, "{} didn't answer: {}", self->id_, error.what());
            co_return;
        }
        // Electron hides its object and keeps its bus name: an item with nothing left to read is
        // gone.
        core::log_debug(kTarget, "dropped the item {}: {}", self->id_, error.what());
        self->gone();
        co_return;
    }
    self->iface_ = read.iface;
    const auto source = icon_source(read.properties);
    const bool in_theme = source.name && environment.in_theme(*source.name);
    std::optional<std::string> icon;
    try {
        icon = co_await environment.pool.run(environment.scheduler, stop,
                                             [source, in_theme, folder = environment.folder] {
                                                 return resolve_icon(source, in_theme, folder);
                                             });
    } catch (const core::Error& error) {
        if (error.kind() == core::ErrorKind::Cancelled) {
            co_return;
        }
    }
    self->item_ = item_of(self->id_, read.properties, std::move(icon));
    self->properties_ = std::move(read.properties);
    self->hooks_.changed();
}

core::Task<void> call_item(core::Scheduler& scheduler, ItemTarget target, std::string method,
                           Glib::VariantContainerBase parameters, std::stop_token stop) {
    [[maybe_unused]] const auto reply =
        co_await platform::dbus::call(scheduler, std::move(target.connection),
                                      {.name = std::move(target.name),
                                       .path = std::move(target.path),
                                       .iface = std::move(target.iface)},
                                      std::move(method), std::move(parameters),
                                      platform::dbus::CallMode::NoAutoStart, std::move(stop));
}

core::Task<bool> call_item_if_known(core::Scheduler& scheduler, ItemTarget target,
                                    std::string method, Glib::VariantContainerBase parameters,
                                    std::stop_token stop) {
    try {
        co_await call_item(scheduler, std::move(target), std::move(method), std::move(parameters),
                           std::move(stop));
        co_return true;
    } catch (const core::Error& error) {
        // An unknown method is as `Missing` as an unknown object; only the object's own absence
        // would be told apart by the name, which the call can't say.
        if (error.kind() == core::ErrorKind::Missing) {
            co_return false;
        }
        throw;
    }
}

} // namespace lunebar::services::tray
