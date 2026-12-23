#include "lunebar/app/ipc/client.hpp"
#include "lunebar/app/ipc/instance.hpp"
#include "lunebar/app/ipc/lock.hpp"
#include "lunebar/app/ipc/paths.hpp"
#include "lunebar/app/ipc/protocol.hpp"
#include "lunebar/testing/temp_dir.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <map>
#include <sys/socket.h>
#include <sys/un.h>
#include <thread>
#include <unistd.h>

using namespace lunebar;
using namespace lunebar::app::ipc;
using namespace std::chrono_literals;
using Catch::Matchers::ContainsSubstring;
using contract::Value;

namespace {

core::Environment environment(std::map<std::string, std::string> variables) {
    return [variables = std::move(variables)](std::string_view name) -> std::optional<std::string> {
        const auto found = variables.find(std::string(name));
        return found == variables.end() ? std::nullopt : std::optional(found->second);
    };
}

Paths paths_in(const testing::TempDir& dir) {
    auto socket = dir.path() / "run/bar.sock";
    auto lock = socket;
    return {.socket = std::move(socket), .lock = lock.replace_extension(".lock")};
}

// A bar that answers one connection with `reply` and records the line it was sent.
class Listener {
public:
    Listener(const std::filesystem::path& socket, std::string reply) {
        std::filesystem::create_directories(socket.parent_path());
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        std::snprintf(address.sun_path, sizeof(address.sun_path), "%s", socket.c_str());
        fd_ = ::socket(AF_UNIX, SOCK_STREAM, 0);
        REQUIRE(fd_ >= 0);
        REQUIRE(::bind(fd_, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0);
        REQUIRE(::listen(fd_, 1) == 0);
        thread_ = std::thread([this, reply = std::move(reply)] { serve(reply); });
    }
    ~Listener() {
        thread_.join();
        close(fd_);
    }
    Listener(const Listener&) = delete;
    Listener& operator=(const Listener&) = delete;

    [[nodiscard]] const std::string& heard() const { return heard_; }

private:
    void serve(const std::string& reply) {
        const int client = accept(fd_, nullptr, nullptr);
        std::array<char, 4096> chunk{};
        while (!heard_.contains('\n')) {
            const auto count = read(client, chunk.data(), chunk.size());
            if (count <= 0) {
                break;
            }
            heard_.append(chunk.data(), static_cast<std::size_t>(count));
        }
        if (!reply.empty()) {
            [[maybe_unused]] const auto sent = write(client, reply.data(), reply.size());
        }
        close(client);
    }

    int fd_ = -1;
    std::string heard_;
    std::thread thread_;
};

} // namespace

TEST_CASE("requests default their args and options", "[app][ipc]") {
    const auto request = parse_request(R"({"command":"info"})");
    REQUIRE(request);
    CHECK(*request == Request::of("info"));
    const auto call = parse_request(R"({"command":"call","args":["vpn",1]})");
    REQUIRE(call);
    CHECK(call->args == Json::parse(R"(["vpn",1])"));
}

TEST_CASE("malformed requests and unknown fields are errors", "[app][ipc]") {
    CHECK_FALSE(parse_request("info"));
    CHECK_FALSE(parse_request(R"({"command":"info","extra":1})"));
    CHECK_FALSE(parse_request(R"({"command":3})"));
    CHECK_FALSE(parse_request(R"({"command":"x","args":{}})"));
    CHECK_FALSE(parse_request(R"({"command":"x","options":[]})"));
    CHECK_FALSE(parse_request(R"([])"));
}

TEST_CASE("a request survives its line", "[app][ipc]") {
    auto request = Request::of("call", Json::parse(R"(["a",{"b":null}])"));
    request.options = Json::parse(R"({"json":true})");
    const auto line = request_line(request);
    CHECK(line.ends_with('\n'));
    CHECK(parse_request(line) == request);
}

TEST_CASE("replies round trip", "[app][ipc]") {
    for (const Reply& reply : {Reply(Json::parse(R"({"a":[1,"b"]})")), Reply(Json()),
                               Reply(std::unexpected(std::string("no such handler")))}) {
        const auto parsed = parse_reply(reply_line(reply));
        REQUIRE(parsed);
        CHECK(*parsed == reply);
    }
}

TEST_CASE("something that is not a reply is said so", "[app][ipc]") {
    const auto parsed = parse_reply("hello\n");
    REQUIRE_FALSE(parsed);
    CHECK_THAT(parsed.error(), ContainsSubstring("malformed reply: hello"));
    CHECK_FALSE(parse_reply(R"({"result":1})"));
}

TEST_CASE("values and JSON convert both ways", "[app][ipc]") {
    const auto value = Value::object({{"n", Value(std::int64_t{3})},
                                      {"f", Value(1.5)},
                                      {"nan", Value(std::nan(""))},
                                      {"s", Value("x")},
                                      {"list", Value::array({Value(true), Value()})},
                                      {"raw", Value::json(R"({"k":[1]})")}});
    const auto json = to_json(value);
    CHECK(json["n"] == 3);
    CHECK(json["nan"].is_null());
    CHECK(json["raw"] == Json::parse(R"({"k":[1]})"));
    const auto back = from_json(json);
    CHECK(back.get("n") == Value(std::int64_t{3}));
    CHECK(back.get("f") == Value(1.5));
    CHECK(back.get("list") == Value::array({Value(true), Value()}));
}

TEST_CASE("the socket is named after the display", "[app][ipc]") {
    const auto paths = Paths::resolve(
        environment({{"XDG_RUNTIME_DIR", "/run/user/1"}, {"WAYLAND_DISPLAY", "wayland-1"}}));
    REQUIRE(paths);
    CHECK(paths->socket == "/run/user/1/lunebar/wayland-1.sock");
    CHECK(paths->lock == "/run/user/1/lunebar/wayland-1.lock");
}

TEST_CASE("a display given as a path uses its base name", "[app][ipc]") {
    const auto paths = Paths::resolve(environment(
        {{"XDG_RUNTIME_DIR", "/run/user/1"}, {"WAYLAND_DISPLAY", "/tmp/nested/wayland-9"}}));
    REQUIRE(paths);
    CHECK(paths->socket == "/run/user/1/lunebar/wayland-9.sock");
}

TEST_CASE("LUNEBAR_SOCKET overrides and needs nothing else", "[app][ipc]") {
    const auto paths = Paths::resolve(environment({{"LUNEBAR_SOCKET", "/tmp/x/bar.sock"}}));
    REQUIRE(paths);
    CHECK(*paths == Paths{.socket = "/tmp/x/bar.sock", .lock = "/tmp/x/bar.lock"});
}

TEST_CASE("a missing display is an error", "[app][ipc]") {
    const auto paths = Paths::resolve(environment({{"XDG_RUNTIME_DIR", "/run/user/1"}}));
    REQUIRE_FALSE(paths);
    CHECK_THAT(paths.error(), ContainsSubstring("WAYLAND_DISPLAY"));
    CHECK_THAT(Paths::resolve(environment({})).error(), ContainsSubstring("XDG_RUNTIME_DIR"));
    CHECK_FALSE(Paths::resolve(environment({{"XDG_RUNTIME_DIR", ""}, {"WAYLAND_DISPLAY", "w"}})));
}

TEST_CASE("the socket's folder is for its owner alone", "[app][ipc]") {
    const testing::TempDir dir;
    const auto paths = paths_in(dir);
    CHECK_FALSE(paths.create_dir());
    CHECK((std::filesystem::status(paths.socket.parent_path()).permissions() &
           std::filesystem::perms::others_all) == std::filesystem::perms::none);
    CHECK_FALSE(paths.create_dir());
}

TEST_CASE("only one holder at a time, and dropping releases", "[app][ipc]") {
    const testing::TempDir dir;
    const auto path = dir.path() / "wayland-1.lock";
    auto lock = InstanceLock::try_take(path);
    REQUIRE(lock);
    CHECK(*lock);
    const auto second = InstanceLock::try_take(path);
    REQUIRE(second);
    CHECK_FALSE(*second);
    CHECK(InstanceLock::holder(path) == getpid());
    lock = std::unexpected(std::string());
    const auto third = InstanceLock::try_take(path);
    REQUIRE(third);
    CHECK(*third);
}

TEST_CASE("a lock in a folder that isn't there is an error", "[app][ipc]") {
    const testing::TempDir dir;
    CHECK_FALSE(InstanceLock::try_take(dir.path() / "none/x.lock"));
    CHECK_FALSE(InstanceLock::holder(dir.path() / "none/x.lock"));
}

TEST_CASE("a second bar is refused with the first one's pid", "[app][ipc]") {
    const testing::TempDir dir;
    const auto first = claim(paths_in(dir), false, 0ms);
    REQUIRE(first);
    const auto second = claim(paths_in(dir), false, 0ms);
    REQUIRE_FALSE(second);
    CHECK_THAT(second.error(), ContainsSubstring(std::format("pid {}", getpid())));
}

TEST_CASE("replace does not wait on a silent bar past its deadline", "[app][ipc]") {
    const testing::TempDir dir;
    const auto paths = paths_in(dir);
    const auto first = claim(paths, false, 0ms);
    REQUIRE(first);
    const Listener silent(paths.socket, "");
    const auto started = std::chrono::steady_clock::now();
    const auto second = claim(paths, true, 200ms);
    REQUIRE_FALSE(second);
    CHECK_THAT(second.error(), ContainsSubstring("didn't quit"));
    CHECK(std::chrono::steady_clock::now() - started < 3s);
}

TEST_CASE("replace waits for the lock", "[app][ipc]") {
    const testing::TempDir dir;
    auto first = claim(paths_in(dir), false, 0ms);
    REQUIRE(first);
    CHECK_FALSE(claim(paths_in(dir), true, 100ms));
    std::thread releaser([&first] {
        std::this_thread::sleep_for(100ms);
        first = std::unexpected(std::string());
    });
    CHECK(claim(paths_in(dir), true, 5s));
    releaser.join();
}

TEST_CASE("a request is sent as a line and its reply read", "[app][ipc]") {
    const testing::TempDir dir;
    const auto socket = dir.path() / "bar.sock";
    const Listener bar(socket, reply_line(Json::parse(R"(["x"])")));
    const auto reply = send(socket, Request::of("echo", Json::parse(R"(["x"])")));
    REQUIRE(reply);
    CHECK(*reply == Reply(Json::parse(R"(["x"])")));
    CHECK(parse_request(bar.heard()) == Request::of("echo", Json::parse(R"(["x"])")));
}

TEST_CASE("a refusal is the reply, not a failure", "[app][ipc]") {
    const testing::TempDir dir;
    const auto socket = dir.path() / "bar.sock";
    const Listener bar(socket, reply_line(std::unexpected(std::string("unknown command 'x'"))));
    const auto reply = send(socket, Request::of("x"));
    REQUIRE(reply);
    REQUIRE_FALSE(*reply);
    CHECK(reply->error() == "unknown command 'x'");
}

TEST_CASE("no socket is no bar, and silence is a broken talk", "[app][ipc]") {
    const testing::TempDir dir;
    const auto socket = dir.path() / "bar.sock";
    const auto none = send(socket, Request::of("info"));
    REQUIRE_FALSE(none);
    CHECK(none.error().kind == Failure::Kind::NoBar);
    CHECK_THAT(none.error().message, ContainsSubstring("no bar is running"));
    const Listener closes(socket, "");
    const auto cut = send(socket, Request::of("info"));
    REQUIRE_FALSE(cut);
    CHECK(cut.error().kind == Failure::Kind::Broken);
}

TEST_CASE("a bar that never answers is given up on", "[app][ipc]") {
    const testing::TempDir dir;
    const auto socket = dir.path() / "bar.sock";
    // Accepts and keeps the connection, so only the limit ends the wait.
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    std::snprintf(address.sun_path, sizeof(address.sun_path), "%s", socket.c_str());
    const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    REQUIRE(fd >= 0);
    REQUIRE(::bind(fd, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0);
    REQUIRE(::listen(fd, 1) == 0);
    const auto reply = send(socket, Request::of("info"), 200ms);
    close(fd);
    REQUIRE_FALSE(reply);
    CHECK_THAT(reply.error().message, ContainsSubstring("did not reply in time"));
}

TEST_CASE("reloading is only asked of a bar that runs", "[app][ipc]") {
    const testing::TempDir dir;
    const auto socket = dir.path() / "bar.sock";
    CHECK(reload_if_running(socket) == false);
    const Listener bar(socket, reply_line(Json()));
    CHECK(reload_if_running(socket) == true);
}
