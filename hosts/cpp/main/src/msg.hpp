#pragma once

// `lunebar msg ...`: the command line that talks to the running bar.

#include "lunebar/app/ipc/paths.hpp"
#include "lunebar/app/ipc/protocol.hpp"

#include <CLI/CLI.hpp>

#include <iosfwd>
#include <optional>
#include <string>
#include <vector>

namespace lunebar::app {

/// Exit statuses of `lunebar msg`, besides 0 and 1.
inline constexpr int kUsageStatus = 2;
inline constexpr int kNoBarStatus = 3;

/// What the command line asked: the request, and whether to print the reply as JSON.
struct MsgCommand {
    ipc::Request request;
    bool json = false;
};

/// The `msg` subcommand of `cli`, and the words it was given.
class MsgCli {
public:
    explicit MsgCli(CLI::App& cli);

    /// The command, once `cli` was parsed and the `msg` subcommand was the one.
    [[nodiscard]] std::optional<MsgCommand> command() const;

private:
    struct Words {
        std::vector<std::string> positional;
        std::optional<std::string> output;
        bool json = false;
    };

    void add(const char* name, const char* description, std::size_t min_words,
             std::size_t max_words, const char* words_help);

    CLI::App& msg_;
    Words words_;
};

/// Sends `command` to the bar on `paths` and prints its reply to `out`, or the failure to `err`:
/// the exit status.
[[nodiscard]] int send_msg(const MsgCommand& command,
                           const std::expected<ipc::Paths, std::string>& paths, std::ostream& out,
                           std::ostream& err);

} // namespace lunebar::app
