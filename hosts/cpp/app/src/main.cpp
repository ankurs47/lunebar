#include "lunebar/core/generated/host_models.hpp"
#include "lunebar/platform/glib_scheduler.hpp"
#include "lunebar/platform/logging.hpp"
#include "lunebar/ui/bar_window.hpp"

#include <glib-unix.h>
#include <gtkmm/application.h>

#include <CLI/CLI.hpp>

#include <chrono>
#include <csignal>
#include <iostream>
#include <memory>

namespace {

int run_bar(bool verbose, int smoke_exit_ms) {
    lunebar::platform::install_crash_handler();
    lunebar::platform::init_logging(verbose);

    auto log = lunebar::platform::logger("app");
    log->info("starting lunebar C++ host (contract {})", lunebar::core::models::kContractVersion);

    auto app = Gtk::Application::create("org.lunebar.Bar", Gio::Application::Flags::NON_UNIQUE);
    lunebar::platform::GlibScheduler scheduler(Glib::MainContext::get_default());
    std::unique_ptr<lunebar::ui::BarWindow> window;
    lunebar::core::ScopedTimer smoke_timer;

    auto quit_handler = [](gpointer user_data) -> gboolean {
        auto* raw_app = static_cast<Gtk::Application*>(user_data);
        raw_app->quit();
        // Keep the source registered until `g_source_remove` runs after `app->run()` returns.
        return G_SOURCE_CONTINUE;
    };
    const guint sigint_id = g_unix_signal_add(SIGINT, quit_handler, app.get());
    const guint sigterm_id = g_unix_signal_add(SIGTERM, quit_handler, app.get());

    app->signal_activate().connect([&]() {
        if (!window) {
            lunebar::ui::BarWindowOptions opts;
            opts.name = "lunebar";
            window = std::make_unique<lunebar::ui::BarWindow>(opts);
            app->add_window(*window);
            window->present();
            log->info("empty bar window presented");
        }
        if (smoke_exit_ms >= 0) {
            smoke_timer = lunebar::core::ScopedTimer(
                scheduler,
                scheduler.after(std::chrono::milliseconds(smoke_exit_ms), [&]() { app->quit(); }));
        }
    });

    app->signal_shutdown().connect([&]() {
        smoke_timer.reset();
        window.reset();
    });

    const int status = app->run(0, nullptr);
    g_source_remove(sigint_id);
    g_source_remove(sigterm_id);
    return status;
}

} // namespace

int main(int argc, char* argv[]) {
    CLI::App cli{"Lunebar Wayland status bar (C++23 host)"};

    bool show_version = false;
    bool verbose = false;
    int smoke_exit_ms = -1;

    cli.add_flag("-V,--version", show_version, "Print version and exit");
    cli.add_flag("-v,--verbose", verbose, "Enable debug logging");
    cli.add_option("--smoke-exit-ms", smoke_exit_ms,
                   "Exit cleanly after N ms once the bar window is presented");

    try {
        cli.parse(argc, argv);
    } catch (const CLI::ParseError& err) {
        return cli.exit(err);
    }

    if (show_version) {
        std::cout << "lunebar " << LUNEBAR_VERSION << " (cpp, contract "
                  << lunebar::core::models::kContractVersion << ")\n";
        return 0;
    }

    return run_bar(verbose, smoke_exit_ms);
}
