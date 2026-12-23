#pragma once

#include "lunebar/app/observer.hpp"
#include "lunebar/app/runtime.hpp"
#include "lunebar/core/bar_hides.hpp"
#include "lunebar/core/bar_plan.hpp"
#include "lunebar/core/reload_state.hpp"
#include "lunebar/core/scheduler.hpp"
#include "lunebar/ui/bar_windows.hpp"
#include "lunebar/ui/styles.hpp"

#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace lunebar::app {

/// Starts a runtime that has the app's host functions registered through the function it is
/// given. The registered functions refer to what that function captured, so the factory must keep
/// it for the bridge's whole life, as `bridge::Options::register_functions` does. Throws
/// `core::Error` when the runtime cannot start.
using BridgeFactory = std::move_only_function<std::shared_ptr<bridge::Bridge>(
    std::move_only_function<void(bridge::Registrar&)>)>;

/// A bar on an output, for `lunebar msg outputs`.
struct BarState {
    std::string name;
    bool visible = true;
};

/// The running bar (`docs/design/architecture.md`, "Reload and errors"): the bar windows and the
/// JS runtimes that fill them. A config change loads the config in a new runtime; if it loads, the
/// bars swap to it and the old runtime is shut down, else the old one keeps running. The windows
/// outlive runtimes.
class App {
public:
    struct Parts {
        /// Keeps the process running while a window is open; null for free-standing windows.
        Glib::RefPtr<Gtk::Application> gtk_app;
        core::Scheduler& scheduler;
        BridgeFactory make_bridge;
        ConfigObserver& observer;
        /// Called when nothing can run the bars (the first runtime cannot start).
        std::move_only_function<void()> quit;
        /// Null where there is no display styling (a test).
        ui::Styles* styles = nullptr;
        /// The outputs showing a fullscreen window, which hide the bars that ask to; empty where
        /// the compositor doesn't tell.
        std::function<std::set<std::string>()> fullscreen_outputs;
    };

    explicit App(Parts parts);
    ~App();

    App(const App&) = delete;
    App& operator=(const App&) = delete;

    /// The compositor is up: starts the first runtime, which fills the bars once it has loaded.
    void start_first_runtime();
    /// Loads the config again in a new runtime; the running one stays until it loads. Before the
    /// first runtime starts there is nothing to reload.
    void reload();
    /// Takes the windows down and frees every runtime.
    void shutdown();

    /// Tells the active runtime which outputs are connected; it answers with `set_bars`.
    void send_outputs();
    /// Maps the bars nothing hides and unmaps the rest, and tells the runtime which are hidden.
    void show_bars();

    [[nodiscard]] std::shared_ptr<Runtime> active() const;
    [[nodiscard]] bool is_reloading() const noexcept { return runtimes_.is_reloading(); }
    [[nodiscard]] const ui::BarWindows& windows() const noexcept { return windows_; }
    /// `lunebar msg bar`: shows, hides or toggles the bars named (all of them without a name), on
    /// the output named (every output without one). The reason when none matches.
    [[nodiscard]] std::expected<void, std::string>
    hide_bars(core::HideAction action, std::optional<std::string_view> name,
              std::optional<std::string_view> output);

    /// The bars on the output `connector`, by name, and whether `msg bar` leaves them shown.
    [[nodiscard]] std::vector<BarState> bars_on(std::string_view connector) const;

    // What a runtime's host functions do (`AppHandlers`).
    /// Which role `runtime` has; none for one that was shut down.
    [[nodiscard]] std::optional<Role> role_of(const Runtime& runtime) const;
    void place(const std::vector<core::Placement>& placements);
    void set_content(std::string_view key, Gtk::Widget& content);
    void apply_styles(const Runtime& runtime);
    /// `runtime`'s config ran. A pending one is accepted: it fills the bars and the old runtime is
    /// shut down.
    void config_loaded(const Runtime& runtime, Role role, bool notify_errors,
                       const std::optional<std::string>& error);
    /// `runtime`'s config failed. A pending one is shut down and the active one stays.
    void config_failed(const Runtime& runtime, Role role, const std::string& error);

private:
    [[nodiscard]] std::shared_ptr<Runtime> new_runtime();
    void boot(const std::shared_ptr<Runtime>& runtime, Role role);
    void accept(bool notify_errors);
    void reject(const std::string& error);
    void tell_bars(std::string_view kind, contract::Value payload);
    void tell_hidden(std::vector<std::string> hidden);
    void request_content();
    void closed(const std::string& key);
    void drop_window(const std::string& key);
    void warn_once_if_nothing_matches(const std::vector<core::Placement>& placements);

    core::Scheduler& scheduler_;
    BridgeFactory make_bridge_;
    ConfigObserver& observer_;
    std::move_only_function<void()> quit_;
    ui::Styles* styles_;
    std::function<std::set<std::string>()> fullscreen_outputs_;
    core::ReloadState<std::shared_ptr<Runtime>> runtimes_;
    bool warned_no_match_ = false;
    // What a deferred call checks before it touches the app.
    std::shared_ptr<const bool> alive_ = std::make_shared<const bool>(true);
    // Last: its close-request handlers call back into the app.
    ui::BarWindows windows_;
    core::BarHides hides_;
};

} // namespace lunebar::app
