#include "lunebar/app/ipc/client.hpp"
#include "lunebar/testing/temp_dir.hpp"

#include "../src/msg.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <sstream>
#include <sys/socket.h>
#include <sys/un.h>
#include <thread>
#include <unistd.h>

using namespace lunebar;
using namespace lunebar::app;
using Catch::Matchers::ContainsSubstring;

namespace {

// The command a line of arguments is, or none for a line that is no `msg` or is refused.
std::optional<MsgCommand> parse(std::vector<std::string> words) {
    CLI::App cli{"lunebar"};
    MsgCli msg(cli);
    std::ranges::reverse(words);
    try {
        cli.parse(words);
    } catch (const CLI::ParseError&) {
        return std::nullopt;
    }
    return msg.command();
}

std::string line_of(const std::optional<MsgCommand>& command) {
    REQUIRE(command);
    return ipc::request_line(command->request);
}

// A bar that answers one connection with `reply`.
class Bar {
public:
    Bar(const std::filesystem::path& socket, std::string reply) {
        // A bar before this one left its socket, as a bar that died would.
        std::filesystem::remove(socket);
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        std::snprintf(address.sun_path, sizeof(address.sun_path), "%s", socket.c_str());
        fd_ = ::socket(AF_UNIX, SOCK_STREAM, 0);
        REQUIRE(fd_ >= 0);
        REQUIRE(::bind(fd_, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0);
        REQUIRE(::listen(fd_, 1) == 0);
        thread_ = std::thread([this, reply = std::move(reply)] {
            const int client = accept(fd_, nullptr, nullptr);
            std::array<char, 4096> chunk{};
            std::string heard;
            while (!heard.contains('\n')) {
                const auto count = read(client, chunk.data(), chunk.size());
                if (count <= 0) {
                    break;
                }
                heard.append(chunk.data(), static_cast<std::size_t>(count));
            }
            (void)write(client, reply.data(), reply.size());
            close(client);
        });
    }
    ~Bar() {
        thread_.join();
        close(fd_);
    }
    Bar(const Bar&) = delete;
    Bar& operator=(const Bar&) = delete;

private:
    int fd_ = -1;
    std::thread thread_;
};

struct Run {
    int status = 0;
    std::string out;
    std::string err;
};

Run send(const MsgCommand& command, const std::expected<ipc::Paths, std::string>& paths) {
    std::ostringstream out;
    std::ostringstream err;
    const int status = send_msg(command, paths, out, err);
    return {.status = status, .out = out.str(), .err = err.str()};
}

ipc::Paths paths_in(const testing::TempDir& dir) {
    return {.socket = dir.path() / "bar.sock", .lock = dir.path() / "bar.lock"};
}

} // namespace

TEST_CASE("messages become requests", "[main][msg]") {
    const auto call = parse({"msg", "call", "theme", "palette", "nord", "--json"});
    REQUIRE(call);
    CHECK(call->json);
    CHECK(line_of(call) ==
          "{\"command\":\"call\",\"args\":[\"theme\",\"palette\",\"nord\"],\"options\":{}}\n");
    CHECK(parse({"msg", "--json", "info"})->json);
    CHECK_FALSE(parse({"msg", "info"})->json);
    CHECK(line_of(parse({"msg", "toggle", "clock", "--output", "DP-1"})) ==
          "{\"command\":\"toggle\",\"args\":[\"clock\"],\"options\":{\"output\":\"DP-1\"}}\n");
    CHECK(line_of(parse({"msg", "close"})) ==
          "{\"command\":\"close\",\"args\":[],\"options\":{}}\n");
    CHECK(line_of(parse({"msg", "bar", "hide", "main", "--output", "A"})) ==
          "{\"command\":\"bar\",\"args\":[\"hide\",\"main\"],\"options\":{\"output\":\"A\"}}\n");
    for (const auto* const verb : {"reload", "outputs", "services", "info", "quit"}) {
        CHECK(ipc::parse_request(line_of(parse({"msg", verb})))->command == verb);
    }
}

TEST_CASE("a message with the wrong words is a usage error", "[main][msg]") {
    CHECK_FALSE(parse({"msg"}));
    CHECK_FALSE(parse({"msg", "open"}));
    CHECK_FALSE(parse({"msg", "open", "a", "b"}));
    CHECK_FALSE(parse({"msg", "reload", "now"}));
    CHECK_FALSE(parse({"msg", "nope"}));
    CHECK_FALSE(parse({"msg", "bar"}));
    CHECK_FALSE(parse({"msg", "bar", "bogus"}));
    CHECK(parse({"msg", "bar", "toggle"}));
}

TEST_CASE("another command is no message", "[main][msg]") {
    CHECK_FALSE(parse({}));
}

TEST_CASE("a reply prints as text or JSON, and a refusal is status 1", "[main][msg]") {
    const testing::TempDir dir;
    const auto paths = paths_in(dir);
    const auto info = *parse({"msg", "info"});
    {
        const Bar bar(paths.socket, ipc::reply_line(ipc::Json::parse(R"({"pid":7,"caps":["a"]})")));
        const auto run = send(info, paths);
        CHECK(run.status == 0);
        CHECK(run.out == "pid: 7\ncaps: a\n");
    }
    {
        const Bar bar(paths.socket, ipc::reply_line(ipc::Json::parse(R"({"pid":7})")));
        auto json = info;
        json.json = true;
        CHECK(send(json, paths).out == "{\"pid\":7}\n");
    }
    {
        const Bar bar(paths.socket, ipc::reply_line(ipc::Json()));
        const auto run = send(*parse({"msg", "reload"}), paths);
        CHECK(run.status == 0);
        CHECK(run.out.empty());
    }
    {
        const Bar bar(paths.socket,
                      ipc::reply_line(std::unexpected(std::string("init.js: SyntaxError"))));
        const auto run = send(*parse({"msg", "reload"}), paths);
        CHECK(run.status == 1);
        CHECK(run.err == "lunebar: init.js: SyntaxError\n");
    }
}

TEST_CASE("no bar is status 3", "[main][msg]") {
    const testing::TempDir dir;
    const auto none = send(*parse({"msg", "info"}), paths_in(dir));
    CHECK(none.status == kNoBarStatus);
    CHECK_THAT(none.err, ContainsSubstring("no bar is running"));
    const auto unresolved =
        send(*parse({"msg", "info"}), std::unexpected(std::string("no display")));
    CHECK(unresolved.status == kNoBarStatus);
    CHECK(unresolved.err == "lunebar: no bar to talk to: no display\n");
}

TEST_CASE("a bar that hangs up is status 1", "[main][msg]") {
    const testing::TempDir dir;
    const auto paths = paths_in(dir);
    const Bar bar(paths.socket, "");
    const auto run = send(*parse({"msg", "info"}), paths);
    CHECK(run.status == 1);
    CHECK_THAT(run.err, ContainsSubstring("talking to the bar"));
}
