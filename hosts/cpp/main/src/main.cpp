// The command line entry point: strips `GTK_THEME` before any thread starts, then runs the
// command. `--test` and `msg` are here so far (`docs/design/architecture.md`, "Tests per layer").
#include "lunebar/platform/log_sink.hpp"
#include "lunebar/ui/icons.hpp"

#include "environment.hpp"
#include "msg.hpp"
#include "test_host.hpp"

#include <glibmm/main.h>
#include <gtk/gtk.h>
#include <gtkmm/init.h>

#include <CLI/CLI.hpp>

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <optional>
#include <string>

namespace lunebar::app {

namespace {

constexpr int kFailed = 1;

// Takes `GTK_THEME`, which overrides the theme Lunebar pins, out of the bar's own environment,
// keeping it for the processes the bar starts and for `host.info()`.
std::optional<std::string> take_gtk_theme() {
    const char* const theme = std::getenv("GTK_THEME");
    if (theme == nullptr) {
        return std::nullopt;
    }
    std::string kept = theme;
    // The first thing `main` does, before any thread exists that could read the environment.
    ::unsetenv("GTK_THEME");
    return kept;
}

// Keeps tests off the user's live display: `tools/bench/run.sh` sets `LUNEBAR_HEADLESS`.
bool on_live_display() {
    const bool display =
        std::getenv("WAYLAND_DISPLAY") != nullptr || std::getenv("DISPLAY") != nullptr;
    return display && std::getenv("LUNEBAR_HEADLESS") == nullptr;
}

// GTK starts only when there is a display, so a widget test can skip (77) without one.
bool start_gtk_if_displayed() {
    if (std::getenv("WAYLAND_DISPLAY") == nullptr || gtk_init_check() == FALSE) {
        return false;
    }
    Gtk::init_gtkmm_internals();
    ui::register_icons();
    return true;
}

// Runs the test module until it calls `host.exit`; its status, or 1 if it couldn't load.
int run_test(const std::filesystem::path& file, std::optional<std::string> user_gtk_theme) {
    if (on_live_display()) {
        std::cerr
            << "refusing to test on a live display: run it as `tools/bench/run.sh <command>`\n";
        return kFailed;
    }
    const auto test_file = std::filesystem::canonical(file);
    const bool display = start_gtk_if_displayed();
    // No cache: a test's requests stay its own. No keyring: a test's secrets come from files, and
    // the user's keyring stays out of it.
    Environment environment({.http_cache = std::nullopt,
                             .keyring = false,
                             .user_gtk_theme = std::move(user_gtk_theme),
                             .icon_in_theme = {},
                             .connectors = {}});
    auto loop = Glib::MainLoop::create();
    std::optional<int> status;
    const ProcessFacts facts{
        .config_dir = test_file.parent_path(), .test_file = test_file, .display = display};
    auto options = environment.bridge_options(
        facts, /*entry_keys=*/false,
        // The first status counts: a module that skips (77) and then stops by throwing stays
        // skipped.
        [&status, loop](int code) {
            status = status.value_or(code);
            loop->quit();
        },
        [&environment, host = std::unique_ptr<TestHost>()](bridge::Registrar& registrar) mutable {
            host = std::make_unique<TestHost>(registrar.bridge(), environment.watcher(),
                                              Environment::embedded());
            contract::bindings::testing::register_handlers(registrar, *host);
        },
        std::cout, std::cerr);
    const auto bridge = bridge::Bridge::start(std::move(options));
    if (const auto imported = bridge->import("lunebar:/lunebar/runtime/test_main.js"); !imported) {
        std::cerr << imported.error().message << '\n';
        return kFailed;
    }
    // A module that finished during the import has exited already; quitting a loop before it runs
    // does nothing.
    if (!status) {
        loop->run();
    }
    bridge->shutdown();
    return status.value_or(kFailed);
}

} // namespace

} // namespace lunebar::app

namespace {

int run(int argc, char** argv) {
    auto user_gtk_theme = lunebar::app::take_gtk_theme();
    lunebar::platform::install_glib_log_sink();
    CLI::App cli{"Lunebar: a Wayland status bar scripted in JavaScript"};
    std::filesystem::path test_file;
    cli.add_option("--test", test_file, "Run a JS test module and exit with its status")
        ->check(CLI::ExistingFile);
    lunebar::app::MsgCli msg(cli);
    try {
        cli.parse(argc, argv);
    } catch (const CLI::ParseError& error) {
        return cli.exit(error) == 0 ? 0 : lunebar::app::kUsageStatus;
    }
    if (const auto command = msg.command()) {
        return lunebar::app::send_msg(
            *command, lunebar::app::ipc::Paths::resolve(lunebar::core::process_environment()),
            std::cout, std::cerr);
    }
    if (!test_file.empty()) {
        return lunebar::app::run_test(test_file, std::move(user_gtk_theme));
    }
    std::cerr << cli.help();
    return lunebar::app::kFailed;
}

} // namespace

int main(int argc, char** argv) {
    try {
        return run(argc, argv);
    } catch (const std::exception& e) {
        std::cerr << "lunebar: " << e.what() << '\n';
        return lunebar::app::kFailed;
    }
}
