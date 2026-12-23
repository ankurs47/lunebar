#pragma once

#include "lunebar/bridge/bridge.hpp"
#include "lunebar/platform/dbus/bus.hpp"
#include "lunebar/platform/gio_apps.hpp"
#include "lunebar/platform/gio_file_watcher.hpp"
#include "lunebar/platform/gio_process_executor.hpp"
#include "lunebar/platform/gio_socket_connector.hpp"
#include "lunebar/platform/glib_scheduler.hpp"
#include "lunebar/platform/libsecret_keyring.hpp"
#include "lunebar/platform/posix_secret_files.hpp"
#include "lunebar/platform/soup_http_client.hpp"
#include "lunebar/platform/soup_websocket_client.hpp"
#include "lunebar/services/compositor/compositor.hpp"
#include "lunebar/services/registry.hpp"

#include <filesystem>
#include <functional>
#include <iosfwd>
#include <memory>
#include <optional>
#include <span>
#include <string>

namespace lunebar::app {

/// What the process is told from outside, for `host.info()`.
struct ProcessFacts {
    std::filesystem::path config_dir;
    std::optional<std::filesystem::path> test_file;
    /// Whether a display is open.
    bool display = false;
};

/// The real platform the host runs on, shared by every runtime of the process: the one place that
/// constructs concrete implementations of what `core` declares (`docs/design/architecture.md`).
class Environment {
public:
    struct Settings {
        /// Where `bar.http` caches; none for no cache (a test's requests stay its own).
        std::optional<std::filesystem::path> http_cache;
        /// Whether `secret` reads the user's keyring before files.
        bool keyring = true;
        /// `GTK_THEME` as the user started the bar with it: `main` takes it out of the
        /// environment so GTK does not obey it, and it is put back for JS and for every program
        /// the bar starts.
        std::optional<std::string> user_gtk_theme;
        /// Whether the icon theme has an icon of that name; none without a display. It runs on
        /// the main thread.
        std::function<bool(const std::string& name)> icon_in_theme;
        /// Where the compositor's outputs get their connector names (GDK's monitors); the bar
        /// sets it, and with it the compositor is the real one. Empty for `--test`.
        services::compositor::generic::ConnectorsSource connectors;
    };

    explicit Environment(const Settings& settings);
    ~Environment();

    Environment(const Environment&) = delete;
    Environment& operator=(const Environment&) = delete;

    [[nodiscard]] core::Scheduler& scheduler() noexcept { return scheduler_; }
    [[nodiscard]] core::ThreadPool& pool() noexcept { return pool_; }
    [[nodiscard]] core::FileWatcher& watcher() noexcept { return watcher_; }
    [[nodiscard]] services::Registry& services() noexcept { return services_; }
    /// The compositor, which starts with the bar (`start`) and until then has no backend.
    [[nodiscard]] services::compositor::Compositor& compositor() noexcept { return *compositor_; }
    /// The JS layer and the CSS built into the binary.
    [[nodiscard]] static std::span<const contract::EmbeddedFile> embedded() noexcept;

    /// What a runtime starts with: these platform pieces and `facts`. `register_functions` adds
    /// the embedder's host functions; `on_exit` is what `host.exit` calls. `entry_keys` is the
    /// compositor's `caps.entry_keys`.
    [[nodiscard]] bridge::Options
    bridge_options(const ProcessFacts& facts, bool entry_keys,
                   std::move_only_function<void(int)> on_exit,
                   std::move_only_function<void(bridge::Registrar&)> register_functions,
                   std::ostream& out, std::ostream& err);

private:
    platform::GlibScheduler scheduler_;
    core::ThreadPool pool_;
    std::optional<std::string> user_gtk_theme_;
    platform::GioProcessExecutor processes_;
    platform::GioFileWatcher watcher_{scheduler_};
    platform::GioSocketConnector sockets_{scheduler_};
    platform::SoupHttpClient http_;
    platform::SoupWebSocketClient websockets_{scheduler_, http_};
    std::optional<platform::LibsecretKeyring> keyring_;
    platform::PosixSecretFiles secret_files_;
    core::AppIndex apps_;
    platform::GioAppLauncher launcher_;
    services::Registry services_;
    std::shared_ptr<services::compositor::Compositor> compositor_;
    platform::dbus::Buses buses_;
};

} // namespace lunebar::app
