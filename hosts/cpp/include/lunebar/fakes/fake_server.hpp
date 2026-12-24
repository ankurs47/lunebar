#pragma once

#include "lunebar/core/process.hpp"

#include <memory>
#include <string>
#include <vector>

namespace lunebar::fakes {

/// What the server answers for a path.
struct Route {
    unsigned status = 200;
    core::StringPairs headers;
    std::string body;
};

/// A request the server got.
struct Hit {
    std::string method;
    std::string path;
    /// As sent, without the `?`; empty without one.
    std::string query;
    /// Names in lower case.
    core::StringPairs headers;
    std::string body;
};

/// A local HTTP server for tests of `bar.http` and `bar.ws`: canned responses by path, answering
/// `If-None-Match` with `304` when a route has an `ETag`, and a record of each request. The
/// WebSocket path echoes what it is sent, except messages that contain `silent`.
class FakeServer {
public:
    /// Listening on a free port of the loopback address. Throws `Glib::Error`.
    FakeServer();
    ~FakeServer();

    FakeServer(const FakeServer&) = delete;
    FakeServer& operator=(const FakeServer&) = delete;

    static constexpr auto kWebSocketPath = "/ws";
    static constexpr auto kSilent = "silent";

    /// `http://127.0.0.1:<port>`, without a trailing slash.
    [[nodiscard]] std::string url() const;
    void route(std::string path, Route route);
    [[nodiscard]] std::vector<Hit> hits() const;
    /// Sends `text` on each open WebSocket connection.
    void push(const std::string& text);
    /// Closes each open WebSocket connection with `code`.
    void close_sockets(unsigned short code);

private:
    struct State;
    std::unique_ptr<State> state_;
};

} // namespace lunebar::fakes
