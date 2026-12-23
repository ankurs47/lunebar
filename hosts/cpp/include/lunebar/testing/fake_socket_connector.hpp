#pragma once

#include "lunebar/core/socket.hpp"

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

namespace lunebar::testing {

/// A `core::SocketConnector` whose connections a test drives by hand.
class FakeSocketConnector final : public core::SocketConnector {
public:
    [[nodiscard]] std::unique_ptr<core::SocketConnection>
    connect(std::string path, core::SocketCallbacks callbacks) override {
        auto connection =
            std::make_unique<Connection>(*this, std::move(path), std::move(callbacks));
        open_.push_back(connection.get());
        return connection;
    }

    /// The paths of the connections that exist now.
    [[nodiscard]] std::vector<std::string> open() const {
        std::vector<std::string> paths;
        for (const auto* connection : open_) {
            paths.push_back(connection->path);
        }
        return paths;
    }

    /// Everything written to the newest connection, in order.
    [[nodiscard]] const std::string& written() const { return open_.back()->sent; }

    // Each report keeps the callbacks alive while it runs: a handler may free the connection.
    void ready(std::optional<std::string> error = std::nullopt) {
        const auto callbacks = last().callbacks;
        callbacks->on_ready(std::move(error));
    }
    void data(std::string_view chunk) {
        const auto callbacks = last().callbacks;
        callbacks->on_data(chunk);
    }
    void end(std::optional<std::string> error = std::nullopt) {
        const auto callbacks = last().callbacks;
        callbacks->on_end(std::move(error));
    }

private:
    struct Connection final : core::SocketConnection {
        Connection(FakeSocketConnector& connector, std::string where, core::SocketCallbacks reports)
            : owner(connector), path(std::move(where)),
              callbacks(std::make_shared<core::SocketCallbacks>(std::move(reports))) {}
        ~Connection() override { std::erase(owner.open_, this); }

        void write(std::string_view text) override { sent += text; }

        FakeSocketConnector& owner;
        std::string path;
        std::shared_ptr<core::SocketCallbacks> callbacks;
        std::string sent;
    };

    [[nodiscard]] Connection& last() { return *open_.back(); }

    std::vector<Connection*> open_;
};

} // namespace lunebar::testing
