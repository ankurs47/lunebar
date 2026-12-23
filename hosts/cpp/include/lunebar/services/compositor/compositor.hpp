#pragma once

// The compositor (`docs/design/capabilities.md`, `svc.compositor`): one backend, chosen at
// startup, fills the lists and reports the capabilities. Both are ready before the first config
// runs and outlive runtimes.

#include "lunebar/core/environment.hpp"
#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/socket.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/platform/wayland/registry.hpp"
#include "lunebar/services/compositor/backend.hpp"
#include "lunebar/services/compositor/generic/outputs.hpp"

#include <chrono>
#include <expected>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace lunebar::services::compositor {

/// The backend named by the environment (`docs/design/architecture.md`, "Selection"):
/// `LUNEBAR_BACKEND` if set, else the first compositor whose socket variable is set, else generic.
[[nodiscard]] std::string choose(const core::Environment& environment);

class Compositor;

/// The compositor over the backend `name` (from `choose`), which falls back to generic when it
/// can't start; an unknown name is generic, logged. `connectors` names the outputs for generic.
[[nodiscard]] std::shared_ptr<Compositor> make_compositor(std::string_view name,
                                                          const core::Environment& environment,
                                                          core::Scheduler& scheduler,
                                                          core::SocketConnector& connector,
                                                          generic::ConnectorsSource connectors);

/// What the compositor's Wayland globals give whatever the backend: blur, window capture and idle
/// inhibit. Probed once, for every backend.
[[nodiscard]] Caps caps_from_globals(const platform::wayland::Globals& globals);

/// The capabilities that hold: the started backend's `own` and what the globals give, less
/// `restrictions` (`LUNEBAR_CAPS`); none if no backend started. Problems in `restrictions` come
/// back to be logged.
[[nodiscard]] Caps::Restricted available(const std::optional<Caps>& own,
                                         const platform::wayland::Globals& globals,
                                         std::string_view restrictions);

class Compositor {
public:
    /// How long the backend's first snapshot may take.
    static constexpr std::chrono::milliseconds kStartTimeout{5000};

    /// A compositor over `backend`; `fallback` takes its place when it can't start.
    explicit Compositor(std::shared_ptr<Backend> backend,
                        std::shared_ptr<Backend> fallback = nullptr)
        : backend_(std::move(backend)), fallback_(std::move(fallback)) {}

    /// Probes the globals once on `display` and starts the backend, falling back if it fails; if
    /// that fails too, no capability holds. The capabilities are the backend's and what the globals
    /// give, less `restrictions` (`LUNEBAR_CAPS`). Logs the backend and what is missing, once.
    [[nodiscard]] core::Task<void> start(core::Scheduler& scheduler, wl_display* display,
                                         std::string restrictions, std::stop_token stop);

    /// Calls `on_change` whenever the lists may have changed: after each snapshot, and once
    /// started.
    void listen(std::function<void()> on_change) { items_.listen(std::move(on_change)); }

    /// Puts `fake` in place of the backend, with `caps`, `workspaces` and `windows` as if it had
    /// sent them, for `lunebar --test`.
    void fake(std::shared_ptr<Backend> fake, Caps caps, std::vector<Workspace> workspaces,
              std::vector<Window> windows);

    /// The bar's outputs or their connector names changed: the lists name outputs by connector.
    void outputs_changed() { backend_->outputs_changed(); }
    /// Runs `command`, or says which capability it needs (`compositor: toggle_overview needs
    /// caps.overview`).
    [[nodiscard]] std::expected<void, std::string> run(const Command& command);
    /// Disconnects the backend, for shutdown.
    void stop() { backend_->stop(); }

    [[nodiscard]] std::string_view name() const noexcept { return backend_->name(); }
    [[nodiscard]] const Caps& caps() const noexcept { return caps_; }
    /// The workspaces; none without `caps.workspaces`, even if the backend has them (a capability
    /// `LUNEBAR_CAPS` removed).
    [[nodiscard]] std::vector<Workspace> workspaces() const;
    /// The windows; none without `caps.windows`.
    [[nodiscard]] std::vector<Window> windows() const;
    /// The outputs showing a fullscreen window: one on an active workspace or, where a window's
    /// workspace isn't known, the focused one. None without `caps.fullscreen`.
    [[nodiscard]] std::set<std::string> fullscreen_outputs() const;
    /// The keyboard layouts; none without `caps.keyboard_layout`.
    [[nodiscard]] KeyboardLayouts keyboard_layouts() const;
    /// The binding mode or submap, none for the default; none without `caps.modes`.
    [[nodiscard]] std::optional<std::string> mode() const;
    /// Niri's overview is open; false without `caps.overview`.
    [[nodiscard]] bool overview() const;

    /// For tests: publishes lists as a backend would, and sets what holds.
    void set_for_test(Lists lists, Caps caps);

private:
    [[nodiscard]] std::vector<Window> windows_with_fields(bool listed) const;
    [[nodiscard]] core::Task<std::optional<Caps>>
    start_probed(core::Scheduler& scheduler, const platform::wayland::Registry& registry,
                 std::stop_token stop);
    [[nodiscard]] core::Task<std::optional<Caps>>
    start_backend(core::Scheduler& scheduler, const platform::wayland::Registry& registry,
                  std::stop_token stop);
    [[nodiscard]] std::string summary() const;

    // The backends fill the lists, so they go first.
    Items items_;
    std::shared_ptr<Backend> backend_;
    std::shared_ptr<Backend> fallback_;
    Caps caps_;
    /// The globals' probe, once made: it can't be destroyed, so it lives as long as this does.
    std::shared_ptr<platform::wayland::Registry> registry_;
};

} // namespace lunebar::services::compositor
