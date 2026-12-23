#pragma once

#include "lunebar/core/error.hpp"
#include "lunebar/core/websocket.hpp"

#include <algorithm>
#include <memory>
#include <vector>

namespace lunebar::testing {

/// A `core::WebSocketClient` whose connections a test drives by hand.
class FakeWebSocketClient final : public core::WebSocketClient {
public:
    [[nodiscard]] std::unique_ptr<core::WebSocketConnection>
    connect(core::WebSocketRequest request, core::WebSocketCallbacks callbacks) override {
        auto connection =
            std::make_unique<Connection>(*this, std::move(request), std::move(callbacks));
        open_.push_back(connection.get());
        return connection;
    }

    /// The requests of the connections that exist now.
    [[nodiscard]] std::vector<core::WebSocketRequest> open() const {
        std::vector<core::WebSocketRequest> requests;
        requests.reserve(open_.size());
        for (const auto* connection : open_) {
            requests.push_back(connection->request);
        }
        return requests;
    }

    /// What the last connection was sent.
    [[nodiscard]] const std::vector<std::string>& sent() const { return open_.back()->sent; }

    // Each report keeps the callbacks alive while it runs: a handler may free the connection.
    void ready(std::optional<std::string> error = std::nullopt) {
        const auto callbacks = open_.back()->callbacks;
        callbacks->on_ready(std::move(error));
    }
    void message(std::string text) {
        const auto callbacks = open_.back()->callbacks;
        callbacks->on_message(std::move(text));
    }
    void end(std::optional<std::string> reason = std::nullopt) {
        const auto callbacks = open_.back()->callbacks;
        open_.back()->closed = true;
        callbacks->on_end(std::move(reason));
    }

private:
    struct Connection final : core::WebSocketConnection {
        Connection(FakeWebSocketClient& client, core::WebSocketRequest asked,
                   core::WebSocketCallbacks reports)
            : owner(client), request(std::move(asked)),
              callbacks(std::make_shared<core::WebSocketCallbacks>(std::move(reports))) {}
        ~Connection() override { std::erase(owner.open_, this); }

        void send(std::string_view text) override {
            if (closed) {
                throw core::Error::failed("the connection is closed");
            }
            sent.emplace_back(text);
        }

        FakeWebSocketClient& owner;
        core::WebSocketRequest request;
        std::shared_ptr<core::WebSocketCallbacks> callbacks;
        std::vector<std::string> sent;
        bool closed = false;
    };

    std::vector<Connection*> open_;
};

} // namespace lunebar::testing
