#include "bar.hpp"

#include "lunebar/app/app.hpp"
#include "lunebar/app/commands.hpp"
#include "lunebar/app/edit_errors.hpp"
#include "lunebar/app/ipc/instance.hpp"
#include "lunebar/core/log.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/platform/dbus/notifier.hpp"
#include "lunebar/platform/line_server.hpp"
#include "lunebar/services/compositor/service.hpp"
#include "lunebar/ui/icons.hpp"
#include "lunebar/ui/styles.hpp"
#include "lunebar/ui/wayland.hpp"

#include "environment.hpp"

#include <gdkmm/display.h>
#include <giomm/listmodel.h>
#include <glib-unix.h>
#include <glibmm/miscutils.h>
#include <gtkmm/application.h>
#include <gtkmm/icontheme.h>
#include <gtkmm/init.h>
#include <gtkmm/settings.h>

#include <csignal>
#include <cstdlib>
#include <iostream>
#include <map>
#include <memory>
#include <vector>

namespace lunebar::app {

namespace {

constexpr auto kApplicationId = "dev.lunebar.Lunebar";

std::string env_or_empty(const char* name) {
    const char* const value = std::getenv(name);
    return value == nullptr ? std::string() : std::string(value);
}

// GTK's own theme, so Lunebar's CSS is the only styling: the user's GTK theme is not read.
void pin_gtk_theme() {
    if (const auto settings = Gtk::Settings::get_default()) {
        settings->property_gtk_theme_name() = "Default";
    }
}

Environment::Settings environment_settings(std::optional<std::string> user_gtk_theme) {
    return {.http_cache = std::filesystem::path(Glib::get_user_cache_dir()) / "lunebar/http",
            .keyring = true,
            .user_gtk_theme = std::move(user_gtk_theme),
            .icon_in_theme =
                [](const std::string& name) {
                    const auto theme = Gtk::IconTheme::get_for_display(Gdk::Display::get_default());
                    return theme->has_icon(name);
                },
            .connectors = ui::wayland_connectors};
}

// The bar owns what lives as long as the process; `run` returns when GTK quits.
class Bar final : public ConfigObserver {
public:
    Bar(BarSettings settings, ipc::InstanceLock lock)
        : settings_(std::move(settings)), lock_(std::move(lock)),
          environment_(environment_settings(settings_.user_gtk_theme)) {
        Gtk::init_gtkmm_internals();
        gtk_app_ = Gtk::Application::create(kApplicationId, Gio::Application::Flags::NON_UNIQUE);
        gtk_app_->signal_startup().connect([this] { startup(); });
        gtk_app_->signal_shutdown().connect([this] { shutdown(); });
    }

    [[nodiscard]] int run() { return gtk_app_->run(0, nullptr); }

    void config_ran(bool notify_errors, const std::optional<std::string>& error) override {
        if (error) {
            core::log_error("config", "{}", *error);
        }
        edit_errors_->config_ran(notify_errors, error);
    }

    void config_failed(const std::string& error) override {
        core::log_error("config", "{}", error);
        edit_errors_->config_failed(error);
    }

    void watch_config(std::span<const std::string> files) override {
        config_watches_.clear();
        for (const auto& file : files) {
            try {
                config_watches_.push_back(environment_.watcher().watch(file, [this, file] {
                    core::log_info("app", "{} changed, reloading the config", file);
                    app_->reload();
                }));
            } catch (const core::Error& e) {
                core::log_warn("app", "can't watch {}: {}", file, e.what());
            }
        }
    }

    void reloaded(const std::expected<void, std::string>& result) override {
        commands_->reloaded(result);
    }

private:
    void startup() {
        if (!ui::layer_shell_supported()) {
            core::log_error("app", "the compositor doesn't support wlr-layer-shell");
            gtk_app_->quit();
            return;
        }
        gtk_app_->hold();
        held_ = true;
        pin_gtk_theme();
        const auto display = Gdk::Display::get_default();
        styles_ = std::make_unique<ui::Styles>(display, settings_.config_dir,
                                               Environment::embedded(), environment_.watcher(),
                                               [this](const std::vector<std::string>& errors) {
                                                   for (const auto& error : errors) {
                                                       core::log_warn("styles", "{}", error);
                                                   }
                                                   edit_errors_->styles_parsed(errors);
                                               });
        ui::register_icons();
        make_app();
        follow_signals();
        listen();
        follow_monitors(display);
        start_compositor();
    }

    void make_app() {
        app_ = std::make_unique<App>(App::Parts{
            .gtk_app = gtk_app_,
            .scheduler = environment_.scheduler(),
            .make_bridge = [this](auto functions) { return make_bridge(std::move(functions)); },
            .observer = *this,
            .quit = [this] { gtk_app_->quit(); },
            .styles = styles_.get(),
            .fullscreen_outputs = [this] { return environment_.compositor().fullscreen_outputs(); },
        });
        commands_ = std::make_unique<Commands>(environment_.scheduler(), *app_, command_facts());
        const auto compositor =
            environment_.services().typed<services::compositor::CompositorService>("compositor");
        compositor->follow([this] { app_->show_bars(); });
    }

    std::shared_ptr<bridge::Bridge>
    make_bridge(std::move_only_function<void(bridge::Registrar&)> app_functions) {
        const ProcessFacts facts{
            .config_dir = settings_.config_dir, .test_file = std::nullopt, .display = true};
        const bool entry_keys = environment_.compositor().caps().has(services::Cap::EntryKeys);
        return bridge::Bridge::start(environment_.bridge_options(
            facts, entry_keys, [this](int /*status*/) { gtk_app_->quit(); },
            std::move(app_functions), std::cout, std::cerr));
    }

    CommandFacts command_facts() {
        return {.version = LUNEBAR_VERSION,
                .config_dir = settings_.config_dir.string(),
                .socket = settings_.paths.socket.string(),
                .log_level = settings_.log_level,
                .backend = [this] { return std::string(environment_.compositor().name()); },
                .caps =
                    [this] {
                        std::vector<std::string> names;
                        for (const auto cap : services::kAllCaps) {
                            if (environment_.compositor().caps().has(cap)) {
                                names.emplace_back(services::name_of(cap));
                            }
                        }
                        return names;
                    },
                .services = [this] { return environment_.services().describe(); }};
    }

    void listen() {
        auto bound = platform::LineServer::bind(environment_.scheduler(), settings_.paths.socket,
                                                line_handler());
        if (bound) {
            server_ = std::move(*bound);
        } else {
            core::log_error("app", "can't listen on {}: {}", settings_.paths.socket.string(),
                            bound.error());
        }
    }

    platform::LineHandler line_handler() {
        return {
            .answer_limit = std::chrono::seconds(10),
            .answer =
                [this](std::string line, std::stop_token stop) {
                    return answer(std::move(line), std::move(stop));
                },
            .refuse =
                [](const std::string& reason) { return ipc::reply_line(std::unexpected(reason)); },
            .replied =
                [this] {
                    if (commands_->quitting()) {
                        gtk_app_->quit();
                    }
                }};
    }

    core::Task<std::string> answer(std::string line, std::stop_token stop) {
        // `commands_` is the bar's, which outlives its server's connections.
        const auto request = ipc::parse_request(line);
        if (!request) {
            co_return ipc::reply_line(std::unexpected(request.error()));
        }
        co_return ipc::reply_line(co_await commands_->answer(*request, std::move(stop)));
    }

    // SIGTERM and SIGINT quit; SIGHUP reloads the config.
    void follow_signals() {
        for (const int signal : {SIGTERM, SIGINT}) {
            signal_sources_.push_back(g_unix_signal_add(
                signal,
                [](gpointer data) -> gboolean {
                    static_cast<Bar*>(data)->gtk_app_->quit();
                    return G_SOURCE_CONTINUE;
                },
                this));
        }
        signal_sources_.push_back(g_unix_signal_add(
            SIGHUP,
            [](gpointer data) -> gboolean {
                static_cast<Bar*>(data)->app_->reload();
                return G_SOURCE_CONTINUE;
            },
            this));
    }

    void follow_monitors(const Glib::RefPtr<Gdk::Display>& display) {
        // The slot reaches the list through the display: holding the list would be a cycle.
        monitors_changed_ = display->get_monitors()->signal_items_changed().connect(
            [this](guint /*position*/, guint /*removed*/, guint /*added*/) {
                follow_connectors(Gdk::Display::get_default()->get_monitors());
                outputs_changed();
            });
        follow_connectors(display->get_monitors());
    }

    // A connector is learned after the monitor appears: each one is watched for it.
    void follow_connectors(const Glib::RefPtr<Gio::ListModel>& monitors) {
        std::map<Gdk::Monitor*, sigc::scoped_connection> present;
        for (guint i = 0; i < monitors->get_n_items(); ++i) {
            const auto monitor = monitors->get_typed_object<Gdk::Monitor>(i);
            auto known = connector_changes_.find(monitor.get());
            present.emplace(monitor.get(),
                            known != connector_changes_.end()
                                ? std::move(known->second)
                                : sigc::scoped_connection(
                                      monitor->property_connector().signal_changed().connect(
                                          [this] { outputs_changed(); })));
        }
        connector_changes_ = std::move(present);
    }

    void outputs_changed() {
        environment_.compositor().outputs_changed();
        app_->send_outputs();
    }

    void start_compositor() {
        auto* const display = ui::wayland_display();
        if (display == nullptr) {
            core::log_error("app", "the display is not Wayland");
            gtk_app_->quit();
            return;
        }
        tasks_.spawn(
            [](std::stop_token stop, Bar* bar, wl_display* wayland) -> core::Task<void> {
                co_await bar->environment_.compositor().start(
                    bar->environment_.scheduler(), wayland, env_or_empty("LUNEBAR_CAPS"), stop);
                // `bar.caps` is read when a config runs: after the capabilities are known.
                bar->environment_.services().set_caps(bar->environment_.compositor().caps());
                bar->app_->start_first_runtime();
            },
            this, display);
    }

    void shutdown() {
        server_.reset();
        tasks_.request_stop();
        for (const auto source : std::exchange(signal_sources_, {})) {
            g_source_remove(source);
        }
        monitors_changed_.disconnect();
        connector_changes_.clear();
        config_watches_.clear();
        app_.reset();
        environment_.compositor().stop();
        styles_.reset();
        if (std::exchange(held_, false)) {
            gtk_app_->release();
        }
    }

    BarSettings settings_;
    ipc::InstanceLock lock_;
    Environment environment_;
    platform::dbus::DesktopNotifier notifier_{environment_.scheduler(),
                                              platform::dbus::Bus::session()};
    std::shared_ptr<EditErrors> edit_errors_ = EditErrors::create(notifier_);
    Glib::RefPtr<Gtk::Application> gtk_app_;
    std::unique_ptr<ui::Styles> styles_;
    std::unique_ptr<App> app_;
    std::unique_ptr<Commands> commands_;
    std::unique_ptr<platform::LineServer> server_;
    std::vector<std::unique_ptr<core::FileWatch>> config_watches_;
    std::vector<guint> signal_sources_;
    sigc::scoped_connection monitors_changed_;
    std::map<Gdk::Monitor*, sigc::scoped_connection> connector_changes_;
    core::TaskScope tasks_;
    bool held_ = false;
};

} // namespace

int run_bar(BarSettings settings) {
    auto lock = ipc::claim(settings.paths, settings.replace);
    if (!lock) {
        core::log_error("app", "{}", lock.error());
        return 1;
    }
    Bar bar(std::move(settings), std::move(*lock));
    return bar.run();
}

} // namespace lunebar::app
