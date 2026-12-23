#pragma once

#include "lunebar/core/async_op.hpp"
#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/platform/wayland/globals.hpp"
#include "lunebar/platform/wayland/queue.hpp"

#include <chrono>
#include <memory>
#include <optional>
#include <stop_token>
#include <wayland-client-protocol.h>

namespace lunebar::platform::wayland {

/// The globals on a connection, probed once on a queue of its own, and the registry to bind them
/// from (a bind may name any queue). The registry can't be destroyed while the compositor may
/// still announce to it, so the queue lives as long as this does and takes the registry's later
/// events.
class Registry {
public:
    /// How long the first round trip may take before the probe gives up.
    static constexpr std::chrono::milliseconds kProbeTimeout{5000};

    /// Fails with "the compositor didn't answer the registry probe" after `timeout`.
    [[nodiscard]] static core::Task<std::shared_ptr<Registry>>
    probe(core::Scheduler& scheduler, wl_display* display, std::stop_token stop,
          std::chrono::milliseconds timeout = kProbeTimeout);
    ~Registry();

    Registry(const Registry&) = delete;
    Registry& operator=(const Registry&) = delete;

    [[nodiscard]] const Globals& globals() const noexcept { return globals_; }
    [[nodiscard]] wl_registry* proxy() const noexcept { return proxy_; }
    [[nodiscard]] wl_display* display() const noexcept { return display_; }

private:
    explicit Registry(wl_display* display);

    core::Task<void> synced(core::Scheduler& scheduler, std::stop_token stop);
    void announced(std::uint32_t name, const char* interface, std::uint32_t version);
    void sync_answered();
    void drop_sync();

    static void on_global(void* data, wl_registry* registry, std::uint32_t name,
                          const char* interface, std::uint32_t version);
    static void on_global_remove(void* data, wl_registry* registry, std::uint32_t name);
    static void on_sync_done(void* data, wl_callback* callback, std::uint32_t serial);
    static const wl_registry_listener kRegistryListener;
    static const wl_callback_listener kSyncListener;

    wl_display* display_;
    Queue queue_;
    wl_registry* proxy_ = nullptr;
    wl_callback* sync_ = nullptr;
    std::optional<core::Completion<void>> waiting_;
    bool probing_ = true;
    Globals globals_;
    std::vector<Global> announced_;
};

} // namespace lunebar::platform::wayland
