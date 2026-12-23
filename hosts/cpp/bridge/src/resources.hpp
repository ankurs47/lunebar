#pragma once

#include "lunebar/contract/resource.hpp"
#include "lunebar/core/files.hpp"
#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/socket.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/core/websocket.hpp"

#include <stop_token>

namespace lunebar::bridge {

/// An owner's cancel token (`io.token`): freeing it cancels what was started under it.
class TokenResource final : public contract::Resource {
public:
    ~TokenResource() override { source_.request_stop(); }

    [[nodiscard]] std::string_view kind() const noexcept override { return "tokens"; }
    [[nodiscard]] std::stop_token stop_token() const noexcept { return source_.get_token(); }

private:
    std::stop_source source_;
};

/// A request while it runs: its coroutine, stopped when `owner` is, or when this is freed.
class TaskResource final : public contract::Resource {
public:
    explicit TaskResource(std::stop_token owner) : link_(std::move(owner), Stopper{&scope_}) {}

    [[nodiscard]] std::string_view kind() const noexcept override { return "tasks"; }
    [[nodiscard]] core::TaskScope& scope() noexcept { return scope_; }

private:
    struct Stopper {
        core::TaskScope* scope;
        void operator()() const noexcept { scope->request_stop(); }
    };

    core::TaskScope scope_;
    std::stop_callback<Stopper> link_; // after `scope_`: it unlinks before the scope goes
};

/// A `watch_file`: freeing it stops the watch.
class WatchResource final : public contract::Resource {
public:
    explicit WatchResource(std::unique_ptr<core::FileWatch> watch) noexcept
        : watch_(std::move(watch)) {}

    [[nodiscard]] std::string_view kind() const noexcept override { return "watches"; }

private:
    std::unique_ptr<core::FileWatch> watch_;
};

/// A `socket`: freeing it closes the connection.
class SocketResource final : public contract::Resource {
public:
    /// `freed` is set when this goes, for the flow that reports to it: a report may free the
    /// socket, and the ones after it are not for a handle that is gone.
    SocketResource(std::unique_ptr<core::SocketConnection> connection,
                   std::shared_ptr<bool> freed) noexcept
        : connection_(std::move(connection)), freed_(std::move(freed)) {}
    ~SocketResource() override { *freed_ = true; }

    [[nodiscard]] std::string_view kind() const noexcept override { return "streams"; }

    /// Queues `text` for the peer.
    void write(std::string_view text) { connection_->write(text); }

private:
    std::unique_ptr<core::SocketConnection> connection_;
    std::shared_ptr<bool> freed_;
};

/// A `websocket`: freeing it closes the connection.
class WebSocketResource final : public contract::Resource {
public:
    explicit WebSocketResource(std::unique_ptr<core::WebSocketConnection> connection) noexcept
        : connection_(std::move(connection)) {}

    [[nodiscard]] std::string_view kind() const noexcept override { return "websockets"; }

    void send(std::string_view text) { connection_->send(text); }

private:
    std::unique_ptr<core::WebSocketConnection> connection_;
};

/// A pending `timeout`: freeing it removes the timer.
class TimerResource final : public contract::Resource {
public:
    explicit TimerResource(core::ScopedTimer timer) noexcept : timer_(std::move(timer)) {}

    [[nodiscard]] std::string_view kind() const noexcept override { return "timers"; }

private:
    core::ScopedTimer timer_;
};

} // namespace lunebar::bridge
