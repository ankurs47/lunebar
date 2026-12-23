#include "lunebar/platform/wayland/registry.hpp"

#include "lunebar/core/error.hpp"
#include "lunebar/core/log.hpp"

namespace lunebar::platform::wayland {

const wl_registry_listener Registry::kRegistryListener = {on_global, on_global_remove};
const wl_callback_listener Registry::kSyncListener = {on_sync_done};

Registry::Registry(wl_display* display) : display_(display), queue_(display) {
    proxy_ = wl_display_get_registry(queue_.proxy_display());
    wl_registry_add_listener(proxy_, &kRegistryListener, this);
}

Registry::~Registry() {
    drop_sync();
    wl_registry_destroy(proxy_);
}

core::Task<std::shared_ptr<Registry>> Registry::probe(core::Scheduler& scheduler,
                                                      wl_display* display, std::stop_token stop,
                                                      std::chrono::milliseconds timeout) {
    const std::shared_ptr<Registry> registry(new Registry(display));
    try {
        co_await core::within(scheduler, timeout, std::move(stop), [&](std::stop_token inner) {
            return registry->synced(scheduler, std::move(inner));
        });
    } catch (const core::Error& error) {
        if (error.kind() != core::ErrorKind::TimedOut) {
            throw;
        }
        throw core::Error::failed(std::format(
            "the compositor didn't answer the registry probe in {} ms", timeout.count()));
    }
    registry->probing_ = false;
    registry->globals_ = Globals(std::move(registry->announced_));
    co_return registry;
}

// Sends a sync, which the compositor answers once it has answered every request before it,
// the registry's globals among them.
core::Task<void> Registry::synced(core::Scheduler& scheduler, std::stop_token stop) {
    co_await core::await_callback<void>(
        scheduler, std::move(stop),
        [this](const core::Completion<void>& done) -> std::move_only_function<void()> {
            waiting_ = done;
            sync_ = wl_display_sync(queue_.proxy_display());
            wl_callback_add_listener(sync_, &kSyncListener, this);
            queue_.flush();
            return [this] { drop_sync(); };
        });
}

void Registry::announced(std::uint32_t name, const char* interface, std::uint32_t version) {
    if (probing_) {
        announced_.push_back({.name = name, .interface = interface, .version = version});
    }
}

void Registry::sync_answered() {
    drop_sync();
    if (waiting_) {
        std::exchange(waiting_, std::nullopt)->set_done();
    }
}

void Registry::drop_sync() {
    if (sync_ != nullptr) {
        wl_callback_destroy(std::exchange(sync_, nullptr));
    }
}

void Registry::on_global(void* data, wl_registry* /*registry*/, std::uint32_t name,
                         const char* interface, std::uint32_t version) {
    static_cast<Registry*>(data)->announced(name, interface, version);
}

void Registry::on_global_remove(void* /*data*/, wl_registry* /*registry*/, std::uint32_t /*name*/) {
}

void Registry::on_sync_done(void* data, wl_callback* /*callback*/, std::uint32_t /*serial*/) {
    static_cast<Registry*>(data)->sync_answered();
}

} // namespace lunebar::platform::wayland
