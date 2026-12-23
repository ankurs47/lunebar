#pragma once

#include "lunebar/app/app.hpp"
#include "lunebar/app/ipc/protocol.hpp"
#include "lunebar/core/async_op.hpp"
#include "lunebar/core/task.hpp"

#include <chrono>
#include <cstdint>
#include <expected>
#include <functional>
#include <map>
#include <memory>
#include <stop_token>
#include <string>
#include <vector>

namespace lunebar::app {

/// What `lunebar msg info` and `services` report that only the embedder knows.
struct CommandFacts {
    std::string version;
    std::string config_dir;
    std::string socket;
    std::string log_level;
    /// The compositor backend's name, and the capabilities it has.
    std::function<std::string()> backend;
    std::function<std::vector<std::string>()> caps;
    /// The services and their feeds, as `Registry::describe` has them.
    std::function<contract::Value()> services;
};

/// What the commands of `lunebar msg` do to the running bar (`docs/design/ipc.md`). A command
/// that needs a config waits for a reload in progress first.
class Commands {
public:
    Commands(core::Scheduler& scheduler, App& app, CommandFacts facts);

    /// The reply to `request`. Throws only when cancelled.
    [[nodiscard]] core::Task<ipc::Reply> answer(ipc::Request request, std::stop_token stop);

    /// A load finished: wakes the `reload` commands waiting for it.
    void reloaded(const std::expected<void, std::string>& result);

    /// Whether `quit` was asked; the embedder quits once the reply is out.
    [[nodiscard]] bool quitting() const noexcept { return quitting_; }

private:
    using Outcome = std::optional<std::string>;

    [[nodiscard]] core::Task<ipc::Reply> dropdown(ipc::Request request, std::stop_token stop);
    [[nodiscard]] core::Task<ipc::Reply> call(ipc::Request request, std::stop_token stop);
    [[nodiscard]] core::Task<ipc::Reply> services(std::stop_token stop);
    [[nodiscard]] core::Task<ipc::Reply> reload(std::stop_token stop);
    [[nodiscard]] ipc::Reply bar(const ipc::Request& request);
    [[nodiscard]] ipc::Json info() const;
    [[nodiscard]] ipc::Json outputs() const;

    /// Returns once no reload is in progress.
    [[nodiscard]] core::Task<void> after_reload(std::stop_token stop);
    [[nodiscard]] core::Task<Outcome> next_reload(std::stop_token stop);

    core::Scheduler& scheduler_;
    App& app_;
    CommandFacts facts_;
    core::Clock::time_point started_;
    bool quitting_ = false;
    // How many loads finished, and how the last went: a `reload` that finished at once has no
    // one to wake.
    std::uint64_t reloads_ = 0;
    Outcome last_reload_;
    // Shared with the cancel functions of the waits, which may outlive the commands' last use.
    struct Waiters {
        std::uint64_t next = 0;
        std::map<std::uint64_t, core::Completion<Outcome>> waiting;
    };
    std::shared_ptr<Waiters> waiters_ = std::make_shared<Waiters>();
};

} // namespace lunebar::app
