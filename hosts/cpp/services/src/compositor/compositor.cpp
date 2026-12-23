#include "lunebar/services/compositor/compositor.hpp"

#include "lunebar/core/error.hpp"
#include "lunebar/core/log.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/services/compositor/generic/generic.hpp"
#include "lunebar/services/compositor/hyprland/hyprland.hpp"
#include "lunebar/services/compositor/niri/niri.hpp"
#include "lunebar/services/compositor/sway/sway.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <ranges>

namespace lunebar::services::compositor {

namespace {

constexpr std::string_view kTarget = "compositor";

template <typename T> std::vector<T> gated(bool allowed, const std::vector<T>& items) {
    return allowed ? items : std::vector<T>();
}

} // namespace

std::string choose(const core::Environment& environment) {
    if (const auto named = environment("LUNEBAR_BACKEND"); named && !named->empty()) {
        return *named;
    }
    static constexpr std::array<std::pair<std::string_view, std::string_view>, 3> by_socket = {{
        {"HYPRLAND_INSTANCE_SIGNATURE", "hyprland"},
        {"NIRI_SOCKET", "niri"},
        {"SWAYSOCK", "sway"},
    }};
    const auto* const found = std::ranges::find_if(
        by_socket, [&](const auto& entry) { return environment(entry.first).has_value(); });
    return found != by_socket.end() ? std::string(found->second) : "generic";
}

std::shared_ptr<Compositor> make_compositor(std::string_view name,
                                            const core::Environment& environment,
                                            core::Scheduler& scheduler,
                                            core::SocketConnector& connector,
                                            generic::ConnectorsSource connectors) {
    auto generic = std::make_shared<generic::Generic>(scheduler, std::move(connectors));
    std::shared_ptr<Backend> backend;
    if (name == "hyprland") {
        backend = std::make_shared<hyprland::Hyprland>(scheduler, connector,
                                                       environment("XDG_RUNTIME_DIR"),
                                                       environment("HYPRLAND_INSTANCE_SIGNATURE"));
    } else if (name == "niri") {
        backend = std::make_shared<niri::Niri>(scheduler, connector, environment("NIRI_SOCKET"));
    } else if (name == "sway") {
        backend = std::make_shared<sway::Sway>(scheduler, connector, environment("SWAYSOCK"));
    } else {
        if (name != "generic") {
            core::log_info("compositor", "no {} backend yet; using generic", name);
        }
        return std::make_shared<Compositor>(std::move(generic));
    }
    return std::make_shared<Compositor>(std::move(backend), std::move(generic));
}

Caps caps_from_globals(const platform::wayland::Globals& globals) {
    const auto capture = globals.has("ext_image_copy_capture_manager_v1") &&
                         globals.has("ext_foreign_toplevel_image_capture_source_manager_v1");
    Caps caps;
    if (globals.has("ext_background_effect_manager_v1")) {
        caps = caps.with(Cap::Blur);
    }
    if (capture) {
        caps = caps.with(Cap::WindowCapture);
    }
    if (globals.has("zwp_idle_inhibit_manager_v1")) {
        caps = caps.with(Cap::StayAwake);
    }
    return caps;
}

Caps::Restricted available(const std::optional<Caps>& own,
                           const platform::wayland::Globals& globals,
                           std::string_view restrictions) {
    const auto caps = own ? own->united_with(caps_from_globals(globals)) : Caps();
    return caps.restricted_by(restrictions);
}

core::Task<void> Compositor::start(core::Scheduler& scheduler, wl_display* display,
                                   std::string restrictions, std::stop_token stop) {
    std::optional<Caps> own;
    std::string failure;
    try {
        registry_ = co_await platform::wayland::Registry::probe(scheduler, display, stop);
        own = co_await start_probed(scheduler, *registry_, stop);
    } catch (const core::Error& error) {
        failure = error.what();
    }
    if (!failure.empty()) {
        core::log_warn(kTarget, "{}", failure);
    }
    const auto globals = registry_ ? registry_->globals() : platform::wayland::Globals();
    auto restricted = available(own, globals, restrictions);
    for (const auto& problem : restricted.problems) {
        core::log_warn(kTarget, "{}", problem);
    }
    caps_ = restricted.caps;
    core::log_info(kTarget, "{}", summary());
    // The capabilities gate the lists, so what readers saw before may have changed.
    items_.changed();
}

// The caps once the backend named, or else generic, has started on `registry`.
core::Task<std::optional<Caps>>
Compositor::start_probed(core::Scheduler& scheduler, const platform::wayland::Registry& registry,
                         std::stop_token stop) {
    auto caps = co_await start_backend(scheduler, registry, stop);
    if (!caps && fallback_ && backend_->name() != fallback_->name()) {
        backend_ = fallback_;
        caps = co_await start_backend(scheduler, registry, stop);
    }
    co_return caps;
}

// The current backend's own caps, or none after logging why it didn't start.
core::Task<std::optional<Caps>>
Compositor::start_backend(core::Scheduler& scheduler, const platform::wayland::Registry& registry,
                          std::stop_token stop) {
    const auto backend = backend_;
    std::string failure;
    std::optional<Caps> caps;
    try {
        caps = co_await core::within(scheduler, kStartTimeout, stop, [&](std::stop_token inner) {
            return backend->start(Wayland{&registry}, items_, std::move(inner));
        });
    } catch (const core::Error& error) {
        failure = error.kind() == core::ErrorKind::TimedOut
                      ? std::format("no answer within {} s", kStartTimeout.count() / 1000)
                      : std::string(error.what());
    }
    if (!failure.empty()) {
        core::log_warn(kTarget, "{} backend: {}", backend->name(), failure);
    }
    co_return caps;
}

void Compositor::fake(std::shared_ptr<Backend> fake, Caps caps, std::vector<Workspace> workspaces,
                      std::vector<Window> windows) {
    backend_ = std::move(fake);
    Lists lists;
    lists.workspaces = std::move(workspaces);
    lists.windows = std::move(windows);
    set_for_test(std::move(lists), caps);
}

void Compositor::set_for_test(Lists lists, Caps caps) {
    caps_ = caps;
    items_.publish(std::move(lists));
}

std::expected<void, std::string> Compositor::run(const Command& command) {
    const auto needs = command.needs();
    if (!caps_.has(needs)) {
        return std::unexpected(
            std::format("compositor: {} needs caps.{}", command.name(), name_of(needs)));
    }
    return backend_->run(command).transform_error(
        [](const std::string& error) { return std::format("compositor: {}", error); });
}

std::vector<Workspace> Compositor::workspaces() const {
    return gated(caps_.has(Cap::Workspaces), items_.lists().workspaces);
}

std::vector<Window> Compositor::windows() const {
    return windows_with_fields(caps_.has(Cap::Windows));
}

// The windows, with each field the capabilities allow; none unless `listed`.
std::vector<Window> Compositor::windows_with_fields(bool listed) const {
    auto windows = gated(listed, items_.lists().windows);
    for (auto& window : windows) {
        window.urgent = window.urgent && caps_.has(Cap::Urgent);
        window.fullscreen = window.fullscreen && caps_.has(Cap::Fullscreen);
        if (!caps_.has(Cap::Columns)) {
            window.column.reset();
        }
        if (!caps_.has(Cap::WindowWorkspaces)) {
            window.workspace.reset();
        }
    }
    return windows;
}

std::set<std::string> Compositor::fullscreen_outputs() const {
    if (!caps_.has(Cap::Fullscreen)) {
        return {};
    }
    const auto listed = workspaces();
    const auto shown = [&](const Window& window) {
        const auto found = window.workspace
                               ? std::ranges::find(listed, *window.workspace, &Workspace::id)
                               : listed.end();
        return found != listed.end() ? found->active : window.focused;
    };
    std::set<std::string> outputs;
    // Fullscreen is its own capability: it holds without `caps.windows`.
    for (const auto& window : windows_with_fields(true)) {
        if (window.fullscreen && window.output && shown(window)) {
            outputs.insert(*window.output);
        }
    }
    return outputs;
}

KeyboardLayouts Compositor::keyboard_layouts() const {
    return caps_.has(Cap::KeyboardLayout) ? items_.lists().keyboard_layouts : KeyboardLayouts();
}

std::optional<std::string> Compositor::mode() const {
    return caps_.has(Cap::Modes) ? items_.lists().mode : std::nullopt;
}

bool Compositor::overview() const {
    return caps_.has(Cap::Overview) && items_.lists().overview;
}

// "generic backend; missing: move_windows, urgent; 2 workspaces, 3 windows"
std::string Compositor::summary() const {
    const auto missing = caps_.missing();
    const auto names = std::views::transform(missing, name_of);
    return std::format("{} backend; missing: {}; {} workspaces, {} windows", name(),
                       missing.empty() ? "none"
                                       : std::ranges::to<std::string>(
                                             names | std::views::join_with(std::string_view(", "))),
                       workspaces().size(), windows().size());
}

} // namespace lunebar::services::compositor
