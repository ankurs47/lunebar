#pragma once

// The generic backend (`docs/design/capabilities.md`): Wayland protocols only, for any compositor
// without an IPC backend. Workspaces from ext-workspace-v1, windows from
// wlr-foreign-toplevel-management, both on the compositor's connection, dispatched by a queue of
// their own.

#include "lunebar/core/scheduler.hpp"
#include "lunebar/platform/wayland/globals.hpp"
#include "lunebar/platform/wayland/queue.hpp"
#include "lunebar/services/compositor/backend.hpp"
#include "lunebar/services/compositor/generic/outputs.hpp"
#include "lunebar/services/compositor/generic/toplevels.hpp"
#include "lunebar/services/compositor/generic/workspaces.hpp"

#include <map>
#include <memory>
#include <optional>
#include <string>

struct wl_callback;
struct wl_registry;
struct wl_seat;
struct ext_workspace_group_handle_v1;
struct ext_workspace_handle_v1;
struct ext_workspace_manager_v1;
struct zwlr_foreign_toplevel_handle_v1;
struct zwlr_foreign_toplevel_manager_v1;

namespace lunebar::services::compositor::generic {

/// What the generic backend gives, from the globals the compositor announced. `windows` covers
/// focusing a window, which activates it on a seat, so it needs one too. No capability that is
/// only a command the protocols lack (`power_off_monitors`) is among them.
[[nodiscard]] Caps caps_from(const platform::wayland::Globals& globals);

/// ext-workspace has no focus: the focused workspace is the active one on the focused window's
/// output, or, without a focused window on a known output, the only active one.
void mark_focused(std::vector<Workspace>& workspaces, const std::vector<Window>& windows);

/// Whether the protocols can run `command`: focusing a workspace or a window, and closing one.
[[nodiscard]] bool supported(const Command& command);

/// The bound protocol objects, the models their events fill, and the lists published from them.
class Protocols {
public:
    Protocols(core::Scheduler& scheduler, const platform::wayland::Registry& registry,
              ConnectorsSource connectors, Items& items);
    ~Protocols();
    Protocols(const Protocols&) = delete;
    Protocols& operator=(const Protocols&) = delete;

    /// Waits for the compositor to send what it has, then publishes it.
    [[nodiscard]] core::Task<void> first_snapshot(std::stop_token stop);
    /// Publishes the lists again, after the connectors changed.
    void publish();
    /// Sends the request for `command`, which `supported` says yes to.
    [[nodiscard]] std::expected<void, std::string> run(const Command& command);

private:
    friend struct Listeners;

    void bind(const platform::wayland::Registry& registry);
    void changed();
    [[nodiscard]] std::expected<void, std::string> focus_workspace(const std::string& id);
    [[nodiscard]] std::expected<void, std::string> focus_window(const std::string& id);
    [[nodiscard]] zwlr_foreign_toplevel_handle_v1* toplevel(const std::string& id) const;
    void drop_sync();

    core::Scheduler& scheduler_;
    ConnectorsSource connectors_;
    Items& items_;
    platform::wayland::Queue queue_;
    wl_registry* registry_ = nullptr;
    wl_callback* sync_ = nullptr;
    std::optional<core::Completion<void>> waiting_;
    Workspaces workspaces_;
    Toplevels toplevels_;
    ext_workspace_manager_v1* workspace_manager_ = nullptr;
    zwlr_foreign_toplevel_manager_v1* toplevel_manager_ = nullptr;
    wl_seat* seat_ = nullptr;
    /// What the commands act on, by the handles' protocol ids.
    std::map<std::uint32_t, ext_workspace_group_handle_v1*> groups_;
    std::map<std::uint32_t, ext_workspace_handle_v1*> workspace_handles_;
    std::map<std::uint32_t, zwlr_foreign_toplevel_handle_v1*> toplevel_handles_;
    /// A publish is posted but hasn't run.
    bool publish_posted_ = false;
    /// Posted work checks it, so it doesn't run after this is gone.
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

class Generic final : public Backend {
public:
    Generic(core::Scheduler& scheduler, ConnectorsSource connectors)
        : scheduler_(scheduler), connectors_(std::move(connectors)) {}

    [[nodiscard]] std::string_view name() const noexcept override { return "generic"; }
    [[nodiscard]] core::Task<Caps> start(Wayland wayland, Items& items,
                                         std::stop_token stop) override;
    // The lists name outputs by connector, which GDK may learn after the protocol named them.
    void outputs_changed() override;
    [[nodiscard]] std::expected<void, std::string> run(const Command& command) override;
    void stop() override { protocols_.reset(); }

private:
    core::Scheduler& scheduler_;
    ConnectorsSource connectors_;
    std::unique_ptr<Protocols> protocols_;
};

} // namespace lunebar::services::compositor::generic
