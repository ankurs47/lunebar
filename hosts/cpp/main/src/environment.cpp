#include "environment.hpp"

#include "lunebar/builtins/builtins.hpp"
#include "lunebar/core/text.hpp"
#include "lunebar/engine/quickjs_engine.hpp"
#include "lunebar/services/audio/service.hpp"
#include "lunebar/services/battery/service.hpp"
#include "lunebar/services/bluetooth/service.hpp"
#include "lunebar/services/brightness/service.hpp"
#include "lunebar/services/compositor/service.hpp"
#include "lunebar/services/location/service.hpp"
#include "lunebar/services/media/service.hpp"
#include "lunebar/services/network/service.hpp"
#include "lunebar/services/power/service.hpp"
#include "lunebar/services/sensors/service.hpp"
#include "lunebar/services/system/service.hpp"
#include "lunebar/services/tray/service.hpp"

#include <glibmm/miscutils.h>

#include <format>
#include <utility>

extern char** environ; // NOLINT(readability-redundant-declaration): POSIX's, in no header

#ifndef LUNEBAR_VERSION
#error "LUNEBAR_VERSION is set by the build"
#endif

namespace lunebar::app {

namespace {

// The environment as the user started the bar with it. Names or values that are not UTF-8 are
// skipped, as JS cannot hold them.
core::StringPairs environment_of(const std::optional<std::string>& user_gtk_theme) {
    core::StringPairs pairs;
    for (char** entry = environ; entry != nullptr && *entry != nullptr; ++entry) {
        const std::string_view text(*entry);
        const auto equals = text.find('=');
        if (equals == std::string_view::npos || equals == 0 || !core::is_valid_utf8(text)) {
            continue;
        }
        pairs.emplace_back(std::string(text.substr(0, equals)),
                           std::string(text.substr(equals + 1)));
    }
    if (user_gtk_theme && core::is_valid_utf8(*user_gtk_theme)) {
        pairs.emplace_back("GTK_THEME", *user_gtk_theme);
    }
    return pairs;
}

core::StringPairs child_environment(const std::optional<std::string>& user_gtk_theme) {
    core::StringPairs pairs;
    if (user_gtk_theme) {
        pairs.emplace_back("GTK_THEME", *user_gtk_theme);
    }
    return pairs;
}

bridge::RuntimeInfo runtime_info(const ProcessFacts& facts,
                                 const std::optional<std::string>& user_gtk_theme) {
    return {.version = LUNEBAR_VERSION,
            .config_dir = facts.config_dir,
            .home_dir = Glib::get_home_dir(),
            .hostname = Glib::get_host_name(),
            .env = environment_of(user_gtk_theme),
            .test_file = facts.test_file,
            .display = facts.display};
}

} // namespace

Environment::Environment(const Settings& settings)
    : user_gtk_theme_(settings.user_gtk_theme),
      processes_(scheduler_, child_environment(user_gtk_theme_)),
      http_(scheduler_, std::format("Lunebar/{}", LUNEBAR_VERSION), settings.http_cache),
      apps_(std::make_shared<platform::GioAppSource>(), pool_, scheduler_) {
    if (settings.keyring) {
        keyring_.emplace(scheduler_);
    }
    // `--test` fakes the compositor, so it has no backend until then.
    const auto process = core::process_environment();
    compositor_ =
        settings.connectors
            ? services::compositor::make_compositor(services::compositor::choose(process), process,
                                                    scheduler_, sockets_, settings.connectors)
            : std::make_shared<services::compositor::Compositor>(
                  std::make_shared<services::compositor::NoBackend>());
    services_.add_always_on(services::compositor::CompositorService::make(compositor_));
    services_.add(services::battery::spec(scheduler_));
    services_.add(services::audio::spec(scheduler_));
    services_.add(services::bluetooth::spec(scheduler_));
    services_.add(services::brightness::spec(scheduler_, processes_));
    services_.add(services::location::spec(scheduler_, pool_, watcher_));
    services_.add(services::media::spec(scheduler_));
    services_.add(services::network::spec(scheduler_, pool_));
    services_.add(services::power::spec(scheduler_));
    services_.add(services::sensors::spec(scheduler_, pool_));
    services_.add(services::system::spec(scheduler_, pool_));
    services_.add(services::tray::spec(
        scheduler_, pool_, [in_theme = settings.icon_in_theme](const std::string& name) {
            return in_theme && in_theme(name);
        }));
}

Environment::~Environment() = default;

std::span<const contract::EmbeddedFile> Environment::embedded() noexcept {
    return builtins::embedded_files();
}

bridge::Options
Environment::bridge_options(const ProcessFacts& facts, bool entry_keys,
                            std::move_only_function<void(int)> on_exit,
                            std::move_only_function<void(bridge::Registrar&)> register_functions,
                            std::ostream& out, std::ostream& err) {
    return {
        .scheduler = scheduler_,
        .processes = processes_,
        .pool = pool_,
        .watcher = watcher_,
        .sockets = sockets_,
        .http = http_,
        .websockets = websockets_,
        .keyring = keyring_ ? &*keyring_ : nullptr,
        .secret_files = secret_files_,
        .apps = apps_,
        .launcher = launcher_,
        .services = services_,
        .buses = buses_,
        .entry_keys = entry_keys,
        .info = runtime_info(facts, user_gtk_theme_),
        .files = builtins::embedded_files(),
        .make_engine = [](contract::EngineHost& host) { return engine::make_quickjs_engine(host); },
        .on_exit = std::move(on_exit),
        .register_functions = std::move(register_functions),
        .out = out,
        .err = err};
}

} // namespace lunebar::app
