#pragma once

#include "lunebar/contract/engine.hpp"
#include "lunebar/contract/engine_host.hpp"
#include "lunebar/contract/generated/host_bindings.hpp"
#include "lunebar/contract/resource.hpp"
#include "lunebar/core/apps.hpp"
#include "lunebar/core/files.hpp"
#include "lunebar/core/http.hpp"
#include "lunebar/core/process.hpp"
#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/secrets.hpp"
#include "lunebar/core/socket.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/core/thread_pool.hpp"
#include "lunebar/core/websocket.hpp"
#include "lunebar/services/registry.hpp"

#include <glibmm/refptr.h>

#include <chrono>
#include <filesystem>
#include <functional>
#include <iosfwd>
#include <memory>
#include <optional>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Gtk {
class Widget;
}

namespace lunebar::platform::dbus {
class Buses;
}

namespace lunebar::bridge {

class Bridge;

/// Whether a subscription's report of this kind is its last: `ended`, or `err` for one that could
/// not open. JS forgets the handle with it, so the bridge does too.
[[nodiscard]] constexpr bool ends_subscription(std::string_view kind) noexcept {
    return kind == "ended" || kind == "err";
}
class CoreHandlers;
class DbusHandlers;
class GeometryHandlers;
class IconHandlers;
class IoHandlers;
class IpcHandlers;
class ServiceHandlers;
class TimeHandlers;
class WidgetHandlers;

using FunctionFn = contract::HostFn;
/// A request: parsed arguments in, the answer out; it ends when `stop` is requested.
using RequestFn = std::move_only_function<core::Task<contract::Value>(
    std::span<const contract::Value>, std::stop_token)>;
/// A subscription: what the handle holds, given where its events go.
using SubscriptionFn = std::move_only_function<std::unique_ptr<contract::Resource>(
    std::span<const contract::Value>, contract::bindings::EventEmitter)>;

/// What the generated `register_handlers` register host functions through. A request's trailing
/// `token, callback` and a subscription's trailing `callback` are taken off before the handler
/// sees the arguments (`docs/design/host.md`, "Calls that report later").
class Registrar {
public:
    explicit Registrar(Bridge& bridge) noexcept : bridge_(bridge) {}

    /// The bridge being set up, for handlers that look at its widgets.
    [[nodiscard]] Bridge& bridge() const noexcept { return bridge_; }

    void register_function(std::string name, FunctionFn fn);
    void register_request(const std::string& name, RequestFn fn);
    void register_subscription(const std::string& name, SubscriptionFn fn);

private:
    Bridge& bridge_;
};

/// What `host.info()` reports. The app reads the process; the bridge passes it on.
struct RuntimeInfo {
    std::string version;
    std::filesystem::path config_dir;
    std::filesystem::path home_dir;
    std::string hostname;
    core::StringPairs env;
    std::optional<std::filesystem::path> test_file;
    bool display = false;
};

using EngineFactory =
    std::move_only_function<std::unique_ptr<contract::Engine>(contract::EngineHost&)>;

struct Options {
    core::Scheduler& scheduler;
    core::ProcessExecutor& processes;
    core::ThreadPool& pool;
    core::FileWatcher& watcher;
    core::SocketConnector& sockets;
    core::HttpClient& http;
    core::WebSocketClient& websockets;
    /// Where `secret` looks first; none in a test that has no keyring.
    core::Keyring* keyring;
    /// Where `secret` falls back to: files under the config directory's `secrets/`.
    core::SecretFiles& secret_files;
    /// The installed apps (one index for every runtime of the process) and what starts them.
    core::AppIndex& apps;
    core::AppLauncher& launcher;
    /// The built-in services (one of each for every runtime of the process).
    services::Registry& services;
    /// The buses `dbus_*` may name.
    platform::dbus::Buses& buses;
    RuntimeInfo info;
    std::span<const contract::EmbeddedFile> files;
    EngineFactory make_engine;
    /// Called by JS's `host.exit(code)`.
    std::move_only_function<void(int)> on_exit;
    /// Adds the embedder's own host functions (the app's: bars, styles, reload). The bridge keeps
    /// it, and what it captured, for its whole life: the functions it registers may refer to that.
    std::move_only_function<void(Registrar&)> register_functions;
    std::ostream& out;
    std::ostream& err;
    std::move_only_function<std::chrono::system_clock::time_point() const> wall_clock = [] {
        return std::chrono::system_clock::now();
    };
};

/// One runtime's engine, the handles JS holds, and the host functions over them
/// (`docs/design/architecture.md`, "The bridge"). The host reaches JS only through `deliver`, which
/// queues while JS runs and dispatches otherwise. Handles are `u32` ids in one table, freed by
/// their owner with `free(id)`; shutdown frees them all.
class Bridge : public std::enable_shared_from_this<Bridge> {
public:
    /// A runtime with Lunebar's host functions installed and nothing imported yet. Throws
    /// `core::Error` when the engine cannot start.
    [[nodiscard]] static std::shared_ptr<Bridge> start(Options options);
    ~Bridge();

    Bridge(const Bridge&) = delete;
    Bridge& operator=(const Bridge&) = delete;

    [[nodiscard]] std::expected<void, contract::JsError> import(std::string_view specifier);

    /// Calls a JS callback: queued while JS runs, so a signal emitted during a host call runs
    /// before that call returns; dropped after shutdown.
    void deliver(contract::Delivery delivery);

    /// Drops the dispatch function, frees every handle, then drops the engine. Safe to call again
    /// and from JS: the engine goes once that entry returns.
    void shutdown();

    /// Throws once the runtime has shut down: a call JS still makes in that entry opens nothing.
    void require_running(std::string_view function) const;
    [[nodiscard]] bool is_shut_down() const noexcept { return engine_ == nullptr; }
    [[nodiscard]] contract::ResourceTable& handles() noexcept { return handles_; }
    [[nodiscard]] const contract::ResourceTable& handles() const noexcept { return handles_; }
    [[nodiscard]] core::Scheduler& scheduler() noexcept { return options_.scheduler; }
    [[nodiscard]] core::ProcessExecutor& processes() noexcept { return options_.processes; }
    [[nodiscard]] core::SocketConnector& sockets() noexcept { return options_.sockets; }
    [[nodiscard]] core::HttpClient& http() noexcept { return options_.http; }
    [[nodiscard]] core::WebSocketClient& websockets() noexcept { return options_.websockets; }
    [[nodiscard]] core::Keyring* keyring() noexcept { return options_.keyring; }
    [[nodiscard]] core::SecretFiles& secret_files() noexcept { return options_.secret_files; }
    [[nodiscard]] core::AppIndex& apps() noexcept { return options_.apps; }
    [[nodiscard]] core::AppLauncher& launcher() noexcept { return options_.launcher; }
    [[nodiscard]] services::Registry& services() noexcept { return options_.services; }
    /// The names and commands this runtime's JS answers to (`bar.ipc`).
    [[nodiscard]] IpcHandlers& ipc() noexcept { return *ipc_handlers_; }
    [[nodiscard]] platform::dbus::Buses& buses() noexcept { return options_.buses; }
    /// Whether the compositor gives keys to a layer surface asked on demand (`caps.entry_keys`):
    /// an `entry` in a dropdown then asks for them.
    [[nodiscard]] bool entry_keys() const noexcept {
        return options_.services.caps().has(services::Cap::EntryKeys);
    }
    [[nodiscard]] const std::filesystem::path& config_dir() const noexcept {
        return options_.info.config_dir;
    }
    [[nodiscard]] core::ThreadPool& pool() noexcept { return options_.pool; }
    [[nodiscard]] core::FileWatcher& watcher() noexcept { return options_.watcher; }
    /// The files a change to which reloads the config: `init.js` (even when it is missing), every
    /// config module the engine loaded, and the files the JS layer tracked, each once.
    [[nodiscard]] std::vector<std::string> module_files() const;

    /// The widget JS holds under `id`; null when there is none (an owner may free its widgets
    /// before a container forgets them).
    [[nodiscard]] Gtk::Widget* find_widget(contract::HandleId id) const;
    /// As `find_widget`, but a missing widget is a `HostError::invalid`.
    [[nodiscard]] Gtk::Widget& widget(contract::HandleId id) const;
    /// A handle for a widget the host made (a test's window): freeing it releases the widget as
    /// one JS built.
    [[nodiscard]] contract::HandleId add_widget(Glib::RefPtr<Gtk::Widget> widget);

    /// The stop token of cancel token `id`: never stopped for 0 (no owner), already stopped for a
    /// token that was freed.
    [[nodiscard]] std::stop_token token_stop(contract::Token id) const;

    /// How many images wait for the apps to be read so as to show an app's icon; for tests, like
    /// the handle table's live count.
    [[nodiscard]] std::size_t waiting_app_icons() const;

    /// Takes a handle that ended by itself out of the table and destroys it on the next turn of the
    /// main loop: it may be the call that is ending it.
    void retire(contract::HandleId id);

private:
    friend class Registrar;
    friend class CoreHandlers;

    explicit Bridge(Options options);
    void install_host_functions();

    contract::Value start_request(std::string_view name, RequestFn& fn,
                                  std::span<const contract::Value> raw);
    contract::Value start_subscription(std::string_view name, SubscriptionFn& fn,
                                       std::span<const contract::Value> raw);
    void report(contract::HandleId id, contract::CallbackId callback, std::string_view kind,
                contract::Value payload);

    Options options_;
    std::vector<std::string> tracked_;
    contract::ResourceTable handles_;
    std::unique_ptr<contract::EngineHost> host_;
    std::unique_ptr<CoreHandlers> core_handlers_;
    std::unique_ptr<DbusHandlers> dbus_handlers_;
    std::unique_ptr<GeometryHandlers> geometry_handlers_;
    std::unique_ptr<IconHandlers> icon_handlers_;
    std::unique_ptr<IoHandlers> io_handlers_;
    std::unique_ptr<IpcHandlers> ipc_handlers_;
    std::unique_ptr<ServiceHandlers> service_handlers_;
    std::unique_ptr<TimeHandlers> time_handlers_;
    std::unique_ptr<WidgetHandlers> widget_handlers_;
    std::unique_ptr<contract::Engine> engine_;
};

} // namespace lunebar::bridge
