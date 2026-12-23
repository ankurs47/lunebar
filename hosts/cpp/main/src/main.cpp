// The command line entry point: strips `GTK_THEME` before any thread starts, then runs the
// command: the bar, `msg`, `check`, `secret` and `--test` (`docs/design/architecture.md`, "Tests
// per layer").
#include "lunebar/core/environment.hpp"
#include "lunebar/core/log_filter.hpp"
#include "lunebar/platform/log_sink.hpp"

#include "bar.hpp"
#include "environment.hpp"
#include "init.hpp"
#include "module.hpp"
#include "msg.hpp"
#include "secret.hpp"

#include <glibmm/miscutils.h>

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

// Where the bar's config is when `--config` didn't say: `~/.config/lunebar`.
std::filesystem::path default_config_dir() {
    return std::filesystem::path(Glib::get_user_config_dir()) / "lunebar";
}

// The folder as a full path, resolved when it exists.
std::filesystem::path resolved_dir(const std::filesystem::path& dir) {
    std::error_code error;
    auto canonical = std::filesystem::canonical(dir, error);
    return error ? std::filesystem::absolute(dir) : canonical;
}

// Runs the bar: its socket is told to the processes it starts, so `lunebar msg` among them
// reaches it.
int start_bar(const std::filesystem::path& config_dir, bool replace, const std::string& log_level,
              const std::optional<std::string>& user_gtk_theme) {
    auto filter = core::LogFilter::parse(log_level);
    if (!filter) {
        std::cerr << "lunebar: --log-level: " << filter.error() << '\n';
        return kUsageStatus;
    }
    core::set_log_filter(std::move(*filter));
    auto paths = ipc::Paths::resolve(core::process_environment());
    if (!paths) {
        std::cerr << "lunebar: " << paths.error() << '\n';
        return kFailed;
    }
    ::setenv("LUNEBAR_SOCKET", paths->socket.c_str(), 1);
    return run_bar(
        {.config_dir = resolved_dir(config_dir.empty() ? default_config_dir() : config_dir),
         .paths = std::move(*paths),
         .replace = replace,
         .log_level = log_level,
         .user_gtk_theme = user_gtk_theme});
}

// The words of the command line, and which command they name.
struct CommandLine {
    CLI::App cli{"Lunebar: a Wayland status bar scripted in JavaScript"};
    std::filesystem::path test_file;
    std::filesystem::path config_dir;
    bool replace = false;
    std::string log_level = "info";
    std::filesystem::path check_dir;
    std::filesystem::path init_dir;
    bool init_types_only = false;
    std::string secret_action;
    std::string secret_name;
    MsgCli msg;
    CLI::App* check;
    CLI::App* init;
    CLI::App* secret;

    CommandLine() : msg(cli), check(add_check()), init(add_init()), secret(add_secret()) {
        cli.add_option("--test", test_file, "Run a JS test module and exit with its status")
            ->check(CLI::ExistingFile)
            ->group("");
        cli.add_option("--config", config_dir, "The config folder (default: ~/.config/lunebar)")
            ->option_text("DIR");
        cli.add_option("--log-level", log_level,
                       "debug, info, warn or error, and SOURCE=LEVEL for one source: "
                       "info,network=debug")
            ->option_text("SPEC");
        cli.add_flag("--replace", replace,
                     "Quit the bar already running on this display, and start");
        cli.set_version_flag("--version", LUNEBAR_VERSION);
    }

    // The command line's status when it is wrong or asks for help; none when it parsed.
    std::optional<int> parse(int argc, char** argv) {
        try {
            cli.parse(argc, argv);
        } catch (const CLI::ParseError& error) {
            return cli.exit(error) == 0 ? 0 : kUsageStatus;
        }
        return std::nullopt;
    }

private:
    CLI::App* add_check() {
        auto* const sub = cli.add_subcommand("check", "Load a config and report what is wrong");
        sub->add_option("DIR", check_dir, "The config folder (default: ~/.config/lunebar)");
        return sub;
    }

    CLI::App* add_init() {
        auto* const sub =
            cli.add_subcommand("init", "Write a starter config and the types an editor checks");
        sub->add_option("DIR", init_dir, "The config folder (default: ~/.config/lunebar)");
        sub->add_flag("--types", init_types_only,
                      "Write only the types, which are always replaced");
        return sub;
    }

    CLI::App* add_secret() {
        auto* const sub = cli.add_subcommand("secret", "Store or remove a secret in the keyring");
        sub->add_option("ACTION", secret_action, "set (the secret is read from stdin) or clear")
            ->required()
            ->check(CLI::IsMember({"set", "clear"}));
        sub->add_option("NAME", secret_name, "What `bar.secret` asks for")->required();
        return sub;
    }
};

int run_command(const CommandLine& line, const std::optional<std::string>& user_gtk_theme) {
    if (const auto message = line.msg.command()) {
        return send_msg(*message, ipc::Paths::resolve(core::process_environment()), std::cout,
                        std::cerr);
    }
    if (line.check->parsed()) {
        return run_check(line.check_dir.empty() ? default_config_dir() : line.check_dir,
                         user_gtk_theme);
    }
    if (line.init->parsed()) {
        return run_init(line.init_dir.empty() ? default_config_dir() : line.init_dir,
                        line.init_types_only, Environment::embedded(), std::cout, std::cerr);
    }
    if (line.secret->parsed()) {
        const auto action = line.secret_action == "set" ? SecretAction::Set : SecretAction::Clear;
        return run_secret(action, line.secret_name, std::cin, std::cerr);
    }
    if (!line.test_file.empty()) {
        return run_test(line.test_file, user_gtk_theme);
    }
    return start_bar(line.config_dir, line.replace, line.log_level, user_gtk_theme);
}

int run(int argc, char** argv) {
    const auto user_gtk_theme = take_gtk_theme();
    platform::install_glib_log_sink();
    CommandLine line;
    if (const auto status = line.parse(argc, argv)) {
        return *status;
    }
    return run_command(line, user_gtk_theme);
}

} // namespace

} // namespace lunebar::app

int main(int argc, char** argv) {
    try {
        return lunebar::app::run(argc, argv);
    } catch (const std::exception& e) {
        std::cerr << "lunebar: " << e.what() << '\n';
        return lunebar::app::kFailed;
    }
}
