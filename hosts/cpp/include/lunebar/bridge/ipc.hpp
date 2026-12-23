#pragma once

// `bar.ipc`: the names and commands JS answers to, and the requests waiting for those answers. A
// request goes to JS as a `call` event, and JS answers it with `ipc_reply`.

#include "lunebar/contract/generated/host_bindings.hpp"
#include "lunebar/contract/value.hpp"
#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/task.hpp"

#include <chrono>
#include <cstdint>
#include <expected>
#include <memory>
#include <stop_token>
#include <string>
#include <vector>

namespace lunebar::bridge {

/// What a request was answered: the value, or the error text.
using IpcAnswer = std::expected<contract::Value, std::string>;

class IpcHandlers final : public contract::bindings::ipc::Handlers {
public:
    /// What a request is for.
    enum class Kind : unsigned char {
        /// `bar.ipc.on(name, ...)`: what `lunebar msg call` reaches.
        Handler,
        /// A command the runtime serves itself (`reload`, `info`, ...).
        Command,
    };

    /// How long JS has to answer.
    static constexpr std::chrono::seconds kAnswerLimit{10};

    explicit IpcHandlers(core::Scheduler& scheduler);
    ~IpcHandlers() override;

    IpcHandlers(const IpcHandlers&) = delete;
    IpcHandlers& operator=(const IpcHandlers&) = delete;

    contract::Value ipc_reply(std::uint32_t request, bool ok,
                              const contract::Value& value) override;
    std::unique_ptr<contract::Resource> ipc_on(std::string name,
                                               contract::bindings::EventEmitter events) override;
    std::unique_ptr<contract::Resource>
    ipc_command(std::string command, contract::bindings::EventEmitter events) override;

    /// The handler names, sorted.
    [[nodiscard]] std::vector<std::string> names() const;

    /// Asks the handler or command `name` with `args`: its answer, or why there is none (no such
    /// handler, a reload dropped it, it took too long). Throws only when cancelled.
    [[nodiscard]] core::Task<IpcAnswer> call(Kind kind, std::string name, contract::ValueArray args,
                                             std::stop_token stop);

    /// Fails every request still waiting: the runtime is going away.
    void abandon();

    /// What registrations and waiting requests share; only the source file knows it.
    struct State;

private:
    core::Scheduler& scheduler_;
    std::shared_ptr<State> state_;
};

} // namespace lunebar::bridge
