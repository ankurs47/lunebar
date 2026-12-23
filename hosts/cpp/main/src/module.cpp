#include "module.hpp"

#include "lunebar/ui/icons.hpp"

#include "environment.hpp"
#include "test_host.hpp"

#include <glibmm/main.h>
#include <gtk/gtk.h>
#include <gtkmm/init.h>

#include <cstdlib>
#include <iostream>
#include <memory>

namespace lunebar::app {

namespace {

constexpr int kFailed = 1;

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

// What a module runs on: no cache, so a test's requests stay its own, and no keyring, so a test's
// secrets come from files and the user's keyring stays out of it.
Environment::Settings module_settings(const std::optional<std::string>& user_gtk_theme) {
    return {.http_cache = std::nullopt,
            .keyring = false,
            .user_gtk_theme = user_gtk_theme,
            .icon_in_theme = {},
            .connectors = {}};
}

struct Module {
    ProcessFacts facts;
    std::string entry;
    // Adds the test host's functions; none for a module that is no test.
    bool test_host = false;
};

// Runs `module` until it calls `host.exit`; its status, or 1 if it couldn't load.
int run_module(const Module& module, const std::optional<std::string>& user_gtk_theme) {
    Environment environment(module_settings(user_gtk_theme));
    auto loop = Glib::MainLoop::create();
    std::optional<int> status;
    auto options = environment.bridge_options(
        module.facts, /*entry_keys=*/false,
        // The first status counts: a module that skips (77) and then stops by throwing stays
        // skipped.
        [&status, loop](int code) {
            status = status.value_or(code);
            loop->quit();
        },
        [&environment, test_host = module.test_host,
         host = std::unique_ptr<TestHost>()](bridge::Registrar& registrar) mutable {
            if (!test_host) {
                return;
            }
            host = std::make_unique<TestHost>(registrar.bridge(), environment.watcher(),
                                              Environment::embedded());
            contract::bindings::testing::register_handlers(registrar, *host);
        },
        std::cout, std::cerr);
    const auto bridge = bridge::Bridge::start(std::move(options));
    if (const auto imported = bridge->import(module.entry); !imported) {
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

int run_test(const std::filesystem::path& file, const std::optional<std::string>& user_gtk_theme) {
    if (on_live_display()) {
        std::cerr
            << "refusing to test on a live display: run it as `tools/bench/run.sh <command>`\n";
        return kFailed;
    }
    const auto test_file = std::filesystem::canonical(file);
    const bool display = start_gtk_if_displayed();
    return run_module({.facts = {.config_dir = test_file.parent_path(),
                                 .test_file = test_file,
                                 .display = display},
                       .entry = "lunebar:/lunebar/runtime/test_main.js",
                       .test_host = true},
                      user_gtk_theme);
}

int run_check(const std::filesystem::path& dir, const std::optional<std::string>& user_gtk_theme) {
    std::error_code error;
    auto config_dir = std::filesystem::canonical(dir, error);
    if (error) {
        config_dir = std::filesystem::absolute(dir);
    }
    return run_module({.facts = {.config_dir = config_dir, .test_file = std::nullopt},
                       .entry = "lunebar:/lunebar/runtime/check_main.js",
                       .test_host = false},
                      user_gtk_theme);
}

} // namespace lunebar::app
