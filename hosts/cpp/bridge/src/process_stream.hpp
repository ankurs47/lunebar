#pragma once

#include "lunebar/contract/generated/host_bindings.hpp"
#include "lunebar/contract/resource.hpp"
#include "lunebar/core/process.hpp"

#include <memory>
#include <string>
#include <vector>

namespace lunebar::bridge {

/// A child JS started with `spawn`: the process, and how its output reaches JS. Freeing the handle
/// stops the child, and it reports nothing after.
class ProcessStream final : public contract::Resource {
public:
    /// Starts `argv` (no shell) in the bar's environment with `env` on top. Its stdout arrives as
    /// `lines` events in batches, its stderr is logged and its tail kept, and `ended` comes last
    /// with `{ error, status, stderr }`. Throws `core::Error` when it cannot start.
    [[nodiscard]] static std::unique_ptr<ProcessStream>
    start(core::ProcessExecutor& executor, std::vector<std::string> argv,
          std::vector<std::pair<std::string, std::string>> env, bool input,
          contract::bindings::EventEmitter events);

    ~ProcessStream() override;

    [[nodiscard]] std::string_view kind() const noexcept override { return "streams"; }

    /// Queues `text` for the child's stdin.
    void write(std::string_view text) { process_->write(text); }

    /// How much of a child's stderr `ended` keeps, in bytes: the end, where the error usually is.
    static constexpr std::size_t kStderrKept = 4096;

private:
    ProcessStream(std::unique_ptr<core::ProcessStream> process,
                  std::shared_ptr<bool> freed) noexcept
        : process_(std::move(process)), freed_(std::move(freed)) {}

    std::unique_ptr<core::ProcessStream> process_;
    /// Shared with the output's flow, which stops reporting once this is set.
    std::shared_ptr<bool> freed_;
};

} // namespace lunebar::bridge
