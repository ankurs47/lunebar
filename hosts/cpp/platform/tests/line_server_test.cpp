#include "lunebar/core/scheduler.hpp"
#include "lunebar/platform/glib_scheduler.hpp"
#include "lunebar/platform/line_server.hpp"
#include "lunebar/testing/temp_dir.hpp"

#include "test_context.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <atomic>
#include <optional>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <thread>
#include <unistd.h>

using namespace lunebar;
using namespace std::chrono_literals;
using Catch::Matchers::ContainsSubstring;
using platform::LineHandler;
using platform::LineServer;

namespace {

// A client on its own thread, as `lunebar msg` is another process: the line it got back.
class Client {
public:
    Client(const std::filesystem::path& socket, std::string bytes, bool close_input = false) {
        thread_ = std::thread([this, socket, bytes = std::move(bytes), close_input] {
            const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
            sockaddr_un address{};
            address.sun_family = AF_UNIX;
            std::snprintf(address.sun_path, sizeof(address.sun_path), "%s", socket.c_str());
            if (fd >= 0 &&
                ::connect(fd, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0) {
                std::size_t sent = 0;
                while (sent < bytes.size()) {
                    const auto count =
                        send(fd, bytes.data() + sent, bytes.size() - sent, MSG_NOSIGNAL);
                    if (count <= 0) {
                        break;
                    }
                    sent += static_cast<std::size_t>(count);
                }
                if (close_input) {
                    shutdown(fd, SHUT_WR);
                }
                reply_text(fd);
            }
            close(fd);
            done_ = true;
        });
    }
    ~Client() { thread_.join(); }
    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;

    [[nodiscard]] bool done() const { return done_; }
    [[nodiscard]] const std::string& reply() const { return reply_; }

private:
    void reply_text(int fd) {
        std::array<char, 4096> chunk{};
        while (!reply_.contains('\n')) {
            const auto count = read(fd, chunk.data(), chunk.size());
            if (count <= 0) {
                break;
            }
            reply_.append(chunk.data(), static_cast<std::size_t>(count));
        }
    }

    std::string reply_;
    std::atomic<bool> done_ = false;
    std::thread thread_;
};

struct Fixture {
    testing::TestContext loop;
    platform::GlibScheduler scheduler{loop.get()};
    testing::TempDir dir;
    std::filesystem::path socket = dir.path() / "bar.sock";
    int replied = 0;
    std::optional<std::string> heard;

    // A server dropped in the test cancelled its reads: they end on the loop, which frees them.
    ~Fixture() { loop.pump_for(50ms); }

    // Coroutines of their own: a lambda's captures would be gone with the closure.
    static core::Task<std::string> echo(Fixture* self, std::string line) {
        self->heard = line;
        co_return "answer to " + line + "\n";
    }
    static core::Task<std::string> silence(core::Scheduler* scheduler, std::stop_token stop) {
        co_await core::sleep_for(*scheduler, 1h, std::move(stop));
        co_return std::string();
    }

    [[nodiscard]] LineHandler handler() {
        return {.answer_limit = 10s,
                .answer = [this](std::string line,
                                 const std::stop_token&) { return echo(this, std::move(line)); },
                .refuse = [](const std::string& reason) { return "refused: " + reason + "\n"; },
                .replied = [this] { ++replied; }};
    }

    // A handler that never answers.
    [[nodiscard]] LineHandler silent_handler() {
        auto silent = handler();
        silent.answer_limit = 100ms;
        silent.answer = [this](const std::string&, std::stop_token stop) {
            return silence(&scheduler, std::move(stop));
        };
        return silent;
    }

    std::string exchange(LineServer& server, std::string bytes, bool close_input = false) {
        const Client client(socket, std::move(bytes), close_input);
        REQUIRE(loop.pump([&client] { return client.done(); }, 5s));
        (void)server;
        return client.reply();
    }
};

} // namespace

TEST_CASE("each request line gets one reply line, and the socket goes with the server",
          "[platform][line_server]") {
    Fixture f;
    {
        auto server = LineServer::bind(f.scheduler, f.socket, f.handler());
        REQUIRE(server);
        CHECK(f.exchange(**server, "one\n") == "answer to one\n");
        CHECK(f.exchange(**server, "two\nignored\n") == "answer to two\n");
        CHECK(f.heard == "two");
        f.loop.pump([&f] { return f.replied == 2; });
        CHECK(f.replied == 2);
        CHECK(std::filesystem::exists(f.socket));
    }
    CHECK_FALSE(std::filesystem::exists(f.socket));
}

TEST_CASE("the socket is its owner's", "[platform][line_server]") {
    Fixture f;
    auto server = LineServer::bind(f.scheduler, f.socket, f.handler());
    REQUIRE(server);
    struct stat info{};
    REQUIRE(stat(f.socket.c_str(), &info) == 0);
    CHECK((info.st_mode & 0777) == 0600);
}

TEST_CASE("a stale socket is replaced", "[platform][line_server]") {
    Fixture f;
    {
        std::ofstream(f.socket) << "stale";
    }
    auto server = LineServer::bind(f.scheduler, f.socket, f.handler());
    REQUIRE(server);
    CHECK(f.exchange(**server, "x\n") == "answer to x\n");
}

TEST_CASE("a socket that can't be made is the reason", "[platform][line_server]") {
    Fixture f;
    const auto server = LineServer::bind(f.scheduler, f.dir.path() / "none/bar.sock", f.handler());
    CHECK_FALSE(server);
}

TEST_CASE("a request without a line is refused", "[platform][line_server]") {
    Fixture f;
    auto server = LineServer::bind(f.scheduler, f.socket, f.handler());
    REQUIRE(server);
    CHECK_THAT(f.exchange(**server, "\n"), ContainsSubstring("refused: empty request"));
    CHECK_THAT(f.exchange(**server, "", true), ContainsSubstring("refused: empty request"));
    CHECK_THAT(f.exchange(**server, std::string(LineServer::kMaxRequest + 8192, 'x')),
               ContainsSubstring("is over"));
    CHECK_FALSE(f.heard);
}

TEST_CASE("a client that sends nothing is told so", "[platform][line_server]") {
    Fixture f;
    auto server = LineServer::bind(f.scheduler, f.socket, f.handler());
    REQUIRE(server);
    CHECK_THAT(f.exchange(**server, ""), ContainsSubstring("refused: no request within 1 s"));
}

TEST_CASE("a handler that never answers is cut off", "[platform][line_server]") {
    Fixture f;
    auto server = LineServer::bind(f.scheduler, f.socket, f.silent_handler());
    REQUIRE(server);
    CHECK_THAT(f.exchange(**server, "x\n"), ContainsSubstring("refused: no answer within 0.1 s"));
}

TEST_CASE("a server dropped with a request in flight is freed", "[platform][line_server]") {
    Fixture f;
    auto server = LineServer::bind(f.scheduler, f.socket, f.silent_handler());
    REQUIRE(server);
    const Client client(f.socket, "x\n");
    f.loop.pump_for(100ms);
    server->reset();
    f.loop.pump_for(50ms);
    CHECK(client.done());
}
