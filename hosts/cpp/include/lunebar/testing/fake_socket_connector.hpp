#pragma once

#include "lunebar/core/socket.hpp"

#include <algorithm>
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

    void ready(std::optional<std::string> error = std::nullopt) {
        last().callbacks.on_ready(std::move(error));
    }
    void data(std::string_view chunk) { last().callbacks.on_data(chunk); }
    void end(std::optional<std::string> error = std::nullopt) {
        last().callbacks.on_end(std::move(error));
    }

private:
    struct Connection final : core::SocketConnection {
        Connection(FakeSocketConnector& connector, std::string where, core::SocketCallbacks reports)
            : owner(connector), path(std::move(where)), callbacks(std::move(reports)) {}
        ~Connection() override { std::erase(owner.open_, this); }

        FakeSocketConnector& owner;
        std::string path;
        core::SocketCallbacks callbacks;
    };

    [[nodiscard]] Connection& last() { return *open_.back(); }

    std::vector<Connection*> open_;
};

} // namespace lunebar::testing
