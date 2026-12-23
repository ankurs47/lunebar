#include "lunebar/services/compositor/generic/generic.hpp"

#include "lunebar/core/async_op.hpp"
#include "lunebar/core/error.hpp"
#include "lunebar/core/log.hpp"
#include "lunebar/platform/wayland/registry.hpp"

#include "ext-workspace-v1-client-protocol.h"
#include "wlr-foreign-toplevel-management-unstable-v1-client-protocol.h"

#include <algorithm>
#include <format>
#include <ranges>
#include <span>
#include <utility>

namespace lunebar::services::compositor::generic {

namespace {

constexpr std::string_view kTarget = "compositor";
constexpr std::string_view kWorkspaces = "ext_workspace_manager_v1";
constexpr std::string_view kToplevels = "zwlr_foreign_toplevel_manager_v1";
constexpr std::string_view kSeat = "wl_seat";
constexpr std::uint32_t kToplevelVersion = 3;

std::uint32_t id_of(void* proxy) {
    return wl_proxy_get_id(static_cast<wl_proxy*>(proxy));
}

std::vector<std::uint32_t> u32s(const wl_array* array) {
    const std::span<const std::uint32_t> words(static_cast<const std::uint32_t*>(array->data),
                                               array->size / sizeof(std::uint32_t));
    return {words.begin(), words.end()};
}

} // namespace

Caps caps_from(const platform::wayland::Globals& globals) {
    Caps caps;
    if (globals.has(kWorkspaces)) {
        caps = caps.united_with(Caps({Cap::Workspaces}));
    }
    if (globals.has(kToplevels)) {
        caps = caps.united_with(Caps({Cap::Fullscreen}));
        if (globals.has(kSeat)) {
            caps = caps.united_with(Caps({Cap::Windows}));
        }
    }
    return caps;
}

void mark_focused(std::vector<Workspace>& workspaces, const std::vector<Window>& windows) {
    const auto focused = std::ranges::find_if(windows, &Window::focused);
    const auto output = focused == windows.end() ? std::nullopt : focused->output;
    const auto only_active = std::ranges::count_if(workspaces, &Workspace::active) == 1;
    for (auto& workspace : workspaces | std::views::filter(&Workspace::active)) {
        workspace.focused = output ? workspace.output == output : only_active;
    }
}

bool supported(const Command& command) {
    using Kind = Command::Kind;
    return command.kind == Kind::FocusWorkspace || command.kind == Kind::FocusWindow ||
           command.kind == Kind::CloseWindow;
}

// The listeners are the protocols' C callbacks: each finds the Protocols in `data` and hands the
// event to the model, in the order the compositor sent them.
struct Listeners {
    static Protocols& of(void* data) { return *static_cast<Protocols*>(data); }

    static void toplevel_created(void* data, zwlr_foreign_toplevel_manager_v1* /*manager*/,
                                 zwlr_foreign_toplevel_handle_v1* handle) {
        auto& self = of(data);
        const auto id = id_of(handle);
        self.toplevels_.created(id);
        self.toplevel_handles_[id] = handle;
        zwlr_foreign_toplevel_handle_v1_add_listener(handle, &kToplevel, data);
    }

    static void toplevels_finished(void* /*data*/, zwlr_foreign_toplevel_manager_v1* /*manager*/) {
        core::log_warn(kTarget, "the compositor stopped sending windows");
    }

    static void title(void* data, zwlr_foreign_toplevel_handle_v1* handle, const char* title) {
        of(data).toplevels_.set_title(id_of(handle), title);
    }

    static void app_id(void* data, zwlr_foreign_toplevel_handle_v1* handle, const char* app_id) {
        of(data).toplevels_.set_app_id(id_of(handle), app_id);
    }

    static void toplevel_output_enter(void* data, zwlr_foreign_toplevel_handle_v1* handle,
                                      wl_output* output) {
        of(data).toplevels_.set_output(id_of(handle), id_of(output), true);
    }

    static void toplevel_output_leave(void* data, zwlr_foreign_toplevel_handle_v1* handle,
                                      wl_output* output) {
        of(data).toplevels_.set_output(id_of(handle), id_of(output), false);
    }

    static void toplevel_state(void* data, zwlr_foreign_toplevel_handle_v1* handle,
                               wl_array* state) {
        of(data).toplevels_.set_states(id_of(handle), u32s(state));
    }

    static void toplevel_done(void* data, zwlr_foreign_toplevel_handle_v1* handle) {
        auto& self = of(data);
        self.toplevels_.done(id_of(handle));
        self.changed();
    }

    static void toplevel_closed(void* data, zwlr_foreign_toplevel_handle_v1* handle) {
        auto& self = of(data);
        const auto id = id_of(handle);
        self.toplevels_.closed(id);
        self.toplevel_handles_.erase(id);
        zwlr_foreign_toplevel_handle_v1_destroy(handle);
        self.changed();
    }

    static void toplevel_parent(void* /*data*/, zwlr_foreign_toplevel_handle_v1* /*handle*/,
                                zwlr_foreign_toplevel_handle_v1* /*parent*/) {}

    static void workspace_group(void* data, ext_workspace_manager_v1* /*manager*/,
                                ext_workspace_group_handle_v1* group) {
        auto& self = of(data);
        const auto id = id_of(group);
        self.workspaces_.group_created(id);
        self.groups_[id] = group;
        ext_workspace_group_handle_v1_add_listener(group, &kGroup, data);
    }

    static void workspace_created(void* data, ext_workspace_manager_v1* /*manager*/,
                                  ext_workspace_handle_v1* workspace) {
        auto& self = of(data);
        const auto id = id_of(workspace);
        self.workspaces_.created(id);
        self.workspace_handles_[id] = workspace;
        ext_workspace_handle_v1_add_listener(workspace, &kWorkspace, data);
    }

    static void workspaces_done(void* data, ext_workspace_manager_v1* /*manager*/) {
        auto& self = of(data);
        self.workspaces_.done();
        self.changed();
    }

    static void workspaces_finished(void* /*data*/, ext_workspace_manager_v1* /*manager*/) {
        core::log_warn(kTarget, "the compositor stopped sending workspaces");
    }

    static void group_capabilities(void* /*data*/, ext_workspace_group_handle_v1* /*group*/,
                                   std::uint32_t /*capabilities*/) {}

    static void group_output_enter(void* data, ext_workspace_group_handle_v1* group,
                                   wl_output* output) {
        of(data).workspaces_.group_output(id_of(group), id_of(output), true);
    }

    static void group_output_leave(void* data, ext_workspace_group_handle_v1* group,
                                   wl_output* output) {
        of(data).workspaces_.group_output(id_of(group), id_of(output), false);
    }

    static void group_workspace_enter(void* data, ext_workspace_group_handle_v1* group,
                                      ext_workspace_handle_v1* workspace) {
        of(data).workspaces_.group_workspace(id_of(group), id_of(workspace), true);
    }

    static void group_workspace_leave(void* data, ext_workspace_group_handle_v1* group,
                                      ext_workspace_handle_v1* workspace) {
        of(data).workspaces_.group_workspace(id_of(group), id_of(workspace), false);
    }

    static void group_removed(void* data, ext_workspace_group_handle_v1* group) {
        auto& self = of(data);
        const auto id = id_of(group);
        self.workspaces_.group_removed(id);
        self.groups_.erase(id);
        ext_workspace_group_handle_v1_destroy(group);
    }

    static void workspace_id(void* data, ext_workspace_handle_v1* workspace, const char* id) {
        of(data).workspaces_.set_id(id_of(workspace), id);
    }

    static void workspace_name(void* data, ext_workspace_handle_v1* workspace, const char* name) {
        of(data).workspaces_.set_name(id_of(workspace), name);
    }

    static void workspace_coordinates(void* data, ext_workspace_handle_v1* workspace,
                                      wl_array* coordinates) {
        of(data).workspaces_.set_coordinates(id_of(workspace), u32s(coordinates));
    }

    static void workspace_state(void* data, ext_workspace_handle_v1* workspace,
                                std::uint32_t state) {
        of(data).workspaces_.set_state(id_of(workspace), state);
    }

    static void workspace_capabilities(void* /*data*/, ext_workspace_handle_v1* /*workspace*/,
                                       std::uint32_t /*capabilities*/) {}

    static void workspace_removed(void* data, ext_workspace_handle_v1* workspace) {
        auto& self = of(data);
        const auto id = id_of(workspace);
        self.workspaces_.removed(id);
        self.workspace_handles_.erase(id);
        ext_workspace_handle_v1_destroy(workspace);
    }

    static void synced(void* data, wl_callback* /*callback*/, std::uint32_t /*serial*/) {
        auto& self = of(data);
        self.drop_sync();
        if (self.waiting_) {
            std::exchange(self.waiting_, std::nullopt)->set_done();
        }
    }

    static const zwlr_foreign_toplevel_manager_v1_listener kToplevelManager;
    static const zwlr_foreign_toplevel_handle_v1_listener kToplevel;
    static const ext_workspace_manager_v1_listener kWorkspaceManager;
    static const ext_workspace_group_handle_v1_listener kGroup;
    static const ext_workspace_handle_v1_listener kWorkspace;
    static const wl_callback_listener kSync;
};

const zwlr_foreign_toplevel_manager_v1_listener Listeners::kToplevelManager = {toplevel_created,
                                                                               toplevels_finished};
const zwlr_foreign_toplevel_handle_v1_listener Listeners::kToplevel = {
    title,          app_id,        toplevel_output_enter, toplevel_output_leave,
    toplevel_state, toplevel_done, toplevel_closed,       toplevel_parent};
const ext_workspace_manager_v1_listener Listeners::kWorkspaceManager = {
    workspace_group, workspace_created, workspaces_done, workspaces_finished};
const ext_workspace_group_handle_v1_listener Listeners::kGroup = {
    group_capabilities,    group_output_enter,    group_output_leave,
    group_workspace_enter, group_workspace_leave, group_removed};
const ext_workspace_handle_v1_listener Listeners::kWorkspace = {
    workspace_id,    workspace_name,         workspace_coordinates,
    workspace_state, workspace_capabilities, workspace_removed};
const wl_callback_listener Listeners::kSync = {synced};

Protocols::Protocols(core::Scheduler& scheduler, const platform::wayland::Registry& registry,
                     ConnectorsSource connectors, Items& items)
    : scheduler_(scheduler), connectors_(std::move(connectors)), items_(items),
      queue_(registry.display()) {
    // A registry of our own, so what is bound from it is dispatched on our queue.
    registry_ = wl_display_get_registry(queue_.proxy_display());
    bind(registry);
}

// Binds what the compositor offers; each manager sends its current state, then changes.
void Protocols::bind(const platform::wayland::Registry& registry) {
    const auto& globals = registry.globals();
    if (const auto* global = globals.find(kWorkspaces)) {
        workspace_manager_ = static_cast<ext_workspace_manager_v1*>(
            wl_registry_bind(registry_, global->name, &ext_workspace_manager_v1_interface, 1));
        ext_workspace_manager_v1_add_listener(workspace_manager_, &Listeners::kWorkspaceManager,
                                              this);
    }
    if (const auto* global = globals.find(kToplevels)) {
        toplevel_manager_ = static_cast<zwlr_foreign_toplevel_manager_v1*>(
            wl_registry_bind(registry_, global->name, &zwlr_foreign_toplevel_manager_v1_interface,
                             std::min(global->version, kToplevelVersion)));
        zwlr_foreign_toplevel_manager_v1_add_listener(toplevel_manager_,
                                                      &Listeners::kToplevelManager, this);
    }
    if (const auto* global = globals.find(kSeat)) {
        seat_ =
            static_cast<wl_seat*>(wl_registry_bind(registry_, global->name, &wl_seat_interface, 1));
    }
}

// Everything made from the queue goes before it does, or libwayland complains.
Protocols::~Protocols() {
    *alive_ = false;
    drop_sync();
    for (const auto& [id, handle] : toplevel_handles_) {
        zwlr_foreign_toplevel_handle_v1_destroy(handle);
    }
    for (const auto& [id, handle] : workspace_handles_) {
        ext_workspace_handle_v1_destroy(handle);
    }
    for (const auto& [id, group] : groups_) {
        ext_workspace_group_handle_v1_destroy(group);
    }
    if (toplevel_manager_ != nullptr) {
        zwlr_foreign_toplevel_manager_v1_stop(toplevel_manager_);
        zwlr_foreign_toplevel_manager_v1_destroy(toplevel_manager_);
    }
    if (workspace_manager_ != nullptr) {
        // `destroy` only frees the proxy; the compositor ends its side on `stop`.
        ext_workspace_manager_v1_stop(workspace_manager_);
        ext_workspace_manager_v1_destroy(workspace_manager_);
    }
    if (seat_ != nullptr) {
        wl_seat_destroy(seat_);
    }
    wl_registry_destroy(registry_);
    queue_.flush();
}

core::Task<void> Protocols::first_snapshot(std::stop_token stop) {
    co_await core::await_callback<void>(
        scheduler_, std::move(stop),
        [this](const core::Completion<void>& done) -> std::move_only_function<void()> {
            waiting_ = done;
            sync_ = wl_display_sync(queue_.proxy_display());
            wl_callback_add_listener(sync_, &Listeners::kSync, this);
            queue_.flush();
            return [this] { drop_sync(); };
        });
    publish();
}

void Protocols::drop_sync() {
    if (sync_ != nullptr) {
        wl_callback_destroy(std::exchange(sync_, nullptr));
    }
}

void Protocols::publish() {
    const auto connectors = connectors_();
    Lists lists;
    lists.windows = toplevels_.list(connectors);
    lists.workspaces = workspaces_.list(connectors);
    mark_focused(lists.workspaces, lists.windows);
    core::log_debug(kTarget, "{} workspaces, {} windows", lists.workspaces.size(),
                    lists.windows.size());
    items_.publish(std::move(lists));
}

// A `done` committed changes: the lists are published once for all that came together.
void Protocols::changed() {
    if (std::exchange(publish_posted_, true)) {
        return;
    }
    scheduler_.post([this, alive = std::weak_ptr<bool>(alive_)] {
        if (alive.lock()) {
            publish_posted_ = false;
            publish();
        }
    });
}

std::expected<void, std::string> Protocols::run(const Command& command) {
    using Kind = Command::Kind;
    switch (command.kind) {
    case Kind::FocusWorkspace:
        return focus_workspace(command.id);
    case Kind::FocusWindow:
        return focus_window(command.id);
    case Kind::CloseWindow: {
        auto* const handle = toplevel(command.id);
        if (handle == nullptr) {
            return std::unexpected(std::format("no window {}", command.id));
        }
        zwlr_foreign_toplevel_handle_v1_close(handle);
        queue_.flush();
        return {};
    }
    default:
        return std::unexpected(std::format("{} isn't supported", command.name()));
    }
}

std::expected<void, std::string> Protocols::focus_workspace(const std::string& id) {
    const auto handle = workspaces_.handle_of(id);
    const auto found = handle ? workspace_handles_.find(*handle) : workspace_handles_.end();
    if (found == workspace_handles_.end()) {
        return std::unexpected(std::format("no workspace {}", id));
    }
    if (workspace_manager_ == nullptr) {
        return std::unexpected("no workspace manager");
    }
    ext_workspace_handle_v1_activate(found->second);
    ext_workspace_manager_v1_commit(workspace_manager_);
    queue_.flush();
    return {};
}

std::expected<void, std::string> Protocols::focus_window(const std::string& id) {
    if (seat_ == nullptr) {
        return std::unexpected("the compositor has no seat");
    }
    auto* const handle = toplevel(id);
    if (handle == nullptr) {
        return std::unexpected(std::format("no window {}", id));
    }
    zwlr_foreign_toplevel_handle_v1_activate(handle, seat_);
    queue_.flush();
    return {};
}

zwlr_foreign_toplevel_handle_v1* Protocols::toplevel(const std::string& id) const {
    const auto handle = toplevels_.handle_of(id);
    const auto found = handle ? toplevel_handles_.find(*handle) : toplevel_handles_.end();
    return found == toplevel_handles_.end() ? nullptr : found->second;
}

core::Task<Caps> Generic::start(Wayland wayland, Items& items, std::stop_token stop) {
    if (wayland.registry == nullptr) {
        throw core::Error::failed("the generic backend needs a Wayland connection");
    }
    const auto* const registry = wayland.registry;
    protocols_ = std::make_unique<Protocols>(scheduler_, *registry, connectors_, items);
    co_await protocols_->first_snapshot(std::move(stop));
    co_return caps_from(registry->globals());
}

void Generic::outputs_changed() {
    if (protocols_) {
        protocols_->publish();
    }
}

std::expected<void, std::string> Generic::run(const Command& command) {
    if (!supported(command)) {
        return std::unexpected(
            std::format("{} isn't supported without a compositor backend", command.name()));
    }
    if (!protocols_) {
        return std::unexpected("the generic backend isn't running");
    }
    return protocols_->run(command);
}

} // namespace lunebar::services::compositor::generic
