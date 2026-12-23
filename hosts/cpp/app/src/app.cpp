#include "lunebar/app/app.hpp"

#include "lunebar/app/app_handlers.hpp"
#include "lunebar/core/log.hpp"
#include "lunebar/ui/bars.hpp"

#include <algorithm>
#include <format>
#include <ranges>
#include <tuple>

namespace lunebar::app {

using contract::Value;

App::App(Parts parts)
    : scheduler_(parts.scheduler), make_bridge_(std::move(parts.make_bridge)),
      observer_(parts.observer), quit_(std::move(parts.quit)), styles_(parts.styles),
      fullscreen_outputs_(std::move(parts.fullscreen_outputs)),
      windows_(std::move(parts.gtk_app), [this](const std::string& key) { closed(key); }) {
}

// Every runtime is shut down by `shutdown`, never dropped: one may have JS on its stack.
App::~App() {
    shutdown();
}

std::shared_ptr<Runtime> App::active() const {
    const auto* const runtime = runtimes_.active();
    return runtime != nullptr ? *runtime : nullptr;
}

std::optional<Role> App::role_of(const Runtime& runtime) const {
    const auto is = [&runtime](const std::shared_ptr<Runtime>* candidate) {
        return candidate != nullptr && candidate->get() == &runtime;
    };
    if (is(runtimes_.active())) {
        return Role::Active;
    }
    if (is(runtimes_.pending())) {
        return Role::Pending;
    }
    return std::nullopt;
}

// A runtime with nothing loaded yet. Its handlers live in its bridge's options.
std::shared_ptr<Runtime> App::new_runtime() {
    auto runtime = std::make_shared<Runtime>();
    auto handlers = std::make_shared<AppHandlers>(*this, alive_, runtime);
    runtime->bridge = make_bridge_([handlers = std::move(handlers)](bridge::Registrar& registrar) {
        contract::bindings::app::register_handlers(registrar, *handlers);
    });
    return runtime;
}

void App::start_first_runtime() {
    std::shared_ptr<Runtime> runtime;
    try {
        runtime = new_runtime();
    } catch (const std::exception& e) {
        // Nothing can fill the bars without a runtime.
        const auto message = std::format("can't start the JS runtime: {}", e.what());
        core::log_error("app", "{}", message);
        observer_.reloaded(std::unexpected(message));
        quit_();
        return;
    }
    if (auto unused = runtimes_.start(runtime); !unused) {
        unused.error()->bridge->shutdown();
        return;
    }
    boot(runtime, Role::Active);
}

void App::reload() {
    if (runtimes_.active() == nullptr) {
        core::log_debug("app", "reload: the first runtime has not started");
        return;
    }
    std::shared_ptr<Runtime> runtime;
    try {
        runtime = new_runtime();
    } catch (const std::exception& e) {
        const auto message = std::format("can't start the JS runtime: {}", e.what());
        core::log_error("app", "{}", message);
        observer_.config_failed(message);
        observer_.reloaded(std::unexpected(message));
        return;
    }
    auto replaced = runtimes_.reload(runtime);
    if (!replaced) {
        replaced.error()->bridge->shutdown();
        return;
    }
    if (const auto& stale = *replaced) {
        stale.value()->bridge->shutdown();
    }
    boot(runtime, Role::Pending);
}

// Runs boot.js, which loads the config and calls back through the app's host functions. The
// runtime is in `runtimes_` already: those calls find it by pointer.
void App::boot(const std::shared_ptr<Runtime>& runtime, Role role) {
    const auto imported = runtime->bridge->import("lunebar:/lunebar/runtime/boot.js");
    if (imported) {
        return;
    }
    const auto message = std::format("boot.js failed: {}", imported.error().describe());
    core::log_error("app", "{}", message);
    // It may have reported its load before it threw, or been replaced by a newer reload since:
    // only a runtime still in the role it started in has anything left to report.
    if (role_of(*runtime) == role) {
        config_failed(*runtime, role, message);
    }
}

void App::config_loaded(const Runtime& runtime, Role role, bool notify_errors,
                        const std::optional<std::string>& error) {
    if (role == Role::Pending) {
        accept(notify_errors);
        return;
    }
    observer_.watch_config(runtime.bridge->tracked_modules());
    observer_.config_ran(notify_errors, error);
    // The bars it placed are up: a reload that came during startup is done.
    observer_.reloaded({});
}

void App::config_failed(const Runtime& runtime, Role role, const std::string& error) {
    if (role == Role::Pending) {
        reject(error);
        return;
    }
    // Even the default did not load: watch init.js, so fixing it brings the bars.
    observer_.watch_config(runtime.bridge->tracked_modules());
    observer_.config_failed(error);
    observer_.reloaded(std::unexpected(error));
}

// The pending runtime loaded: it fills the bars, and the old one is shut down.
void App::accept(bool notify_errors) {
    const auto old = runtimes_.accept();
    if (!old) {
        return;
    }
    // A copy: what the calls below do may reach back into the app.
    const auto fresh = *runtimes_.active();
    // Frees its widgets, which leave the windows; the new runtime fills them below.
    (*old)->bridge->shutdown();
    windows_.forget_content();
    // Before its styles, whose errors it may not want shown.
    observer_.config_ran(notify_errors, std::nullopt);
    apply_styles(*fresh);
    observer_.watch_config(fresh->bridge->tracked_modules());
    send_outputs();
    observer_.reloaded({});
}

void App::reject(const std::string& error) {
    const auto failed = runtimes_.reject();
    if (!failed) {
        return;
    }
    // From the failed runtime's own JS: shutdown is safe there, its engine goes once the entry
    // returns.
    (*failed)->bridge->shutdown();
    observer_.config_failed(error);
    observer_.reloaded(std::unexpected(error));
}

void App::shutdown() {
    windows_.close_all();
    for (const auto& runtime : runtimes_.take_all()) {
        runtime->bridge->shutdown();
    }
}

void App::apply_styles(const Runtime& runtime) {
    if (styles_ != nullptr && runtime.styles) {
        styles_->configure(runtime.styles->theme, runtime.styles->base_style);
    }
}

void App::tell_bars(std::string_view kind, Value payload) {
    if (const auto runtime = active(); runtime && runtime->bars) {
        runtime->bars->emit(kind, std::move(payload));
    }
}

void App::send_outputs() {
    tell_bars("outputs", ui::describe_outputs());
}

// Brings the windows in line with `placements`, then asks for the content they lack.
void App::place(const std::vector<core::Placement>& placements) {
    const auto plan = windows_.plan(placements);
    for (const auto& key : plan.remove) {
        drop_window(key);
    }
    for (const auto& placement : plan.create) {
        windows_.open(placement);
    }
    warn_once_if_nothing_matches(placements);
    show_bars();
    request_content();
}

void App::set_content(std::string_view key, Gtk::Widget& content) {
    windows_.set_content(key, content);
}

void App::show_bars() {
    tell_hidden(windows_.show(hides_.keys(), fullscreen_outputs_ ? fullscreen_outputs_()
                                                                 : std::set<std::string>()));
}

std::expected<void, std::string> App::hide_bars(core::HideAction action,
                                                std::optional<std::string_view> name,
                                                std::optional<std::string_view> output) {
    std::vector<core::HideTarget> bars;
    for (const auto& window : windows_.open_windows()) {
        bars.push_back({.key = window.key, .name = window.options.name, .output = window.output});
    }
    if (auto applied = hides_.apply(action, bars, name, output); !applied) {
        return applied;
    }
    show_bars();
    return {};
}

std::vector<BarState> App::bars_on(std::string_view connector) const {
    std::vector<BarState> bars;
    for (const auto& window : windows_.open_windows()) {
        if (window.output == connector) {
            bars.push_back({.name = window.options.name, .visible = !hides_.contains(window.key)});
        }
    }
    std::ranges::sort(bars, {},
                      [](const BarState& bar) { return std::tie(bar.name, bar.visible); });
    return bars;
}

// Tells the active runtime which bars are hidden, when that changed, so it closes their
// dropdowns and refuses to open them.
void App::tell_hidden(std::vector<std::string> hidden) {
    const auto runtime = active();
    if (!runtime || !runtime->bars || runtime->hidden == hidden) {
        return;
    }
    auto keys = hidden | std::views::transform([](const auto& key) { return Value(key); }) |
                std::ranges::to<contract::ValueArray>();
    runtime->hidden = std::move(hidden);
    tell_bars("hidden", Value::array(std::move(keys)));
}

void App::request_content() {
    for (const auto& wanted : windows_.wanting_content()) {
        tell_bars("build", Value::object({{"key", Value(wanted.key)},
                                          {"bar", Value(wanted.bar)},
                                          {"output", ui::describe_output(wanted.output)}}));
    }
}

// The compositor closed a bar's surface (its output went, or it was disabled): the window goes on
// the next turn of the loop, not from inside its own signal, and bars are placed again if its
// output is still there.
void App::closed(const std::string& key) {
    scheduler_.post([this, alive = std::weak_ptr(alive_), key] {
        if (alive.expired()) {
            return;
        }
        drop_window(key);
        send_outputs();
    });
}

// A window's content has its owner in the runtime disposed first (`unbuild`), which frees the
// content's widgets and runs its cleanups; the window goes after.
void App::drop_window(const std::string& key) {
    if (windows_.has_content(key)) {
        tell_bars("unbuild", Value::object({{"key", Value(key)}}));
    }
    windows_.close(key);
}

void App::warn_once_if_nothing_matches(const std::vector<core::Placement>& placements) {
    const auto connected = ui::describe_outputs();
    if (warned_no_match_ || !placements.empty() || connected.items().empty()) {
        return;
    }
    warned_no_match_ = true;
    const auto names = connected.items() | std::views::transform(ui::output_label) |
                       std::views::join_with(std::string(", ")) | std::ranges::to<std::string>();
    core::log_warn("app", "no bar matches any connected output: {}", names);
}

} // namespace lunebar::app
