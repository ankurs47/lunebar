#include "msg.hpp"

#include "lunebar/app/ipc/client.hpp"
#include "lunebar/app/ipc/text.hpp"

#include <limits>
#include <ostream>

namespace lunebar::app {

namespace {

constexpr std::size_t kAnyWords = std::numeric_limits<int>::max();

} // namespace

MsgCli::MsgCli(CLI::App& cli)
    : msg_(*cli.add_subcommand("msg", "Talk to the running bar")->require_subcommand(1)) {
    msg_.add_flag("--json", words_.json, "Print the reply as JSON");
    add("open", "Open a dropdown", 1, 1, "NAME");
    add("close", "Close a dropdown, or every one", 0, 1, "NAME");
    add("toggle", "Open a dropdown, or close it if it is open", 1, 1, "NAME");
    add("bar", "Show, hide or toggle bars: ACTION [BAR]", 1, 2, "ACTION [BAR]");
    add("call", "Call a handler of the config (bar.ipc.on), or list them", 0, kAnyWords,
        "[NAME [ARGS...]]");
    add("reload", "Reload the config", 0, 0, "");
    add("outputs", "List the outputs and their bars", 0, 0, "");
    add("services", "List the services and their feeds", 0, 0, "");
    add("info", "Show what the bar is running on", 0, 0, "");
    add("quit", "Quit the bar", 0, 0, "");
}

void MsgCli::add(const char* name, const char* description, std::size_t min_words,
                 std::size_t max_words, const char* words_help) {
    auto* const sub = msg_.add_subcommand(name, description);
    sub->add_flag("--json", words_.json, "Print the reply as JSON");
    if (max_words > 0) {
        auto* const words =
            sub->add_option("words", words_.positional, words_help)
                ->expected(static_cast<int>(min_words), static_cast<int>(max_words));
        if (min_words > 0) {
            words->required();
        }
    }
    const std::string verb = name;
    if (verb == "bar") {
        // Not sent: a word that is no action is a mistake with no bar running, too.
        sub->final_callback([this] {
            const auto& action = words_.positional.front();
            if (action != "show" && action != "hide" && action != "toggle") {
                throw CLI::ValidationError("ACTION", "'" + action + "' isn't show, hide or toggle");
            }
        });
    }
    if (verb == "open" || verb == "close" || verb == "toggle" || verb == "bar") {
        sub->add_option("--output", words_.output, "Only on this output (a connector name)");
    }
}

std::optional<MsgCommand> MsgCli::command() const {
    if (!msg_.parsed()) {
        return std::nullopt;
    }
    for (const auto* const sub :
         msg_.get_subcommands([](const CLI::App* each) { return each->parsed(); })) {
        auto request = ipc::Request::of(sub->get_name());
        for (const auto& word : words_.positional) {
            request.args.push_back(word);
        }
        if (words_.output) {
            request.options["output"] = *words_.output;
        }
        return MsgCommand{.request = std::move(request), .json = words_.json};
    }
    return std::nullopt;
}

int send_msg(const MsgCommand& command, const std::expected<ipc::Paths, std::string>& paths,
             std::ostream& out, std::ostream& err) {
    if (!paths) {
        err << "lunebar: no bar to talk to: " << paths.error() << '\n';
        return kNoBarStatus;
    }
    const auto reply = ipc::send(paths->socket, command.request);
    if (!reply) {
        err << "lunebar: " << reply.error().message << '\n';
        return reply.error().kind == ipc::Failure::Kind::NoBar ? kNoBarStatus : 1;
    }
    if (!*reply) {
        err << "lunebar: " << reply->error() << '\n';
        return 1;
    }
    const auto printed = command.json ? (*reply)->dump() : ipc::text(command.request, **reply);
    if (!printed.empty()) {
        out << printed << '\n';
    }
    return 0;
}

} // namespace lunebar::app
