#pragma once

#include "lunebar/core/task.hpp"

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lunebar::core {

/// Specification for launching an external child process.
struct ProcessSpec {
    std::vector<std::string> argv = {};
    std::optional<std::string> cwd = std::nullopt;
    std::vector<std::pair<std::string, std::string>> env = {};
    bool inherit_env = true;
    std::optional<std::string> stdin_data = std::nullopt;

    [[nodiscard]] bool operator==(const ProcessSpec&) const = default;
};

/// Buffered output from a one-shot process execution.
struct ProcessOutput {
    int exit_code = 0;
    std::string stdout_text;
    std::string stderr_text;

    [[nodiscard]] bool operator==(const ProcessOutput&) const = default;
};

/// Callbacks for a streaming child process.
struct ProcessCallbacks {
    std::move_only_function<void(std::string_view)> on_stdout;
    std::move_only_function<void(std::string_view)> on_stderr;
    std::move_only_function<void(int exit_code, std::optional<std::string> error)> on_exit;
};

/// RAII handle for a running streaming child process. Destroying the handle stops the process.
class ProcessStream {
public:
    virtual ~ProcessStream() = default;

    virtual void terminate() = 0;
    virtual void kill() = 0;
};

/// Abstract process execution interface (implemented by OS/GIO backends and test fakes).
class ProcessExecutor {
public:
    virtual ~ProcessExecutor() = default;

    [[nodiscard]] virtual Task<ProcessOutput>
    run(const ProcessSpec& spec, std::chrono::milliseconds timeout, std::stop_token stop) = 0;

    [[nodiscard]] virtual std::unique_ptr<ProcessStream> spawn(const ProcessSpec& spec,
                                                               ProcessCallbacks callbacks) = 0;
};

} // namespace lunebar::core
