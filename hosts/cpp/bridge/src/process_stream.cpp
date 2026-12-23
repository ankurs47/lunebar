#include "process_stream.hpp"

#include "lunebar/contract/value.hpp"
#include "lunebar/core/lines.hpp"
#include "lunebar/core/log.hpp"

#include <algorithm>

namespace lunebar::bridge {

using contract::Value;
using contract::bindings::EventEmitter;

namespace {

/// What a child's output has become on its way to JS. Shared by the three callbacks.
struct Flow {
    std::string program;
    EventEmitter events;
    core::LineSplitter out;
    core::LineSplitter err;
    std::string stderr_kept;
    /// Whether `stderr_kept` holds a line: it can be empty and still hold a blank one.
    bool has_stderr_line = false;
    /// Set by the resource when JS frees it, possibly from inside an event this emits.
    std::shared_ptr<bool> freed = std::make_shared<bool>(false);

    void on_stdout(std::string_view chunk) {
        if (auto lines = out.push(chunk)) {
            events.emit("lines", Value(std::move(*lines)));
        }
    }

    void on_stderr(std::string_view chunk) {
        if (auto lines = err.push(chunk)) {
            keep_stderr(*lines);
        }
    }

    // Logs a batch of stderr lines and keeps whole lines from the last `kStderrKept` bytes, or the
    // end of the last line when that alone is longer.
    void keep_stderr(const std::string& batch) {
        for (std::size_t start = 0; start <= batch.size();) {
            const auto end = std::min(batch.find('\n', start), batch.size());
            core::log_info("process", "{}: {}", program,
                           std::string_view(batch).substr(start, end - start));
            start = end + 1;
        }
        if (has_stderr_line) {
            stderr_kept.push_back('\n');
        }
        stderr_kept += batch;
        has_stderr_line = true;
        trim_stderr();
    }

    void trim_stderr() {
        if (stderr_kept.size() <= ProcessStream::kStderrKept) {
            return;
        }
        auto cut = stderr_kept.size() - ProcessStream::kStderrKept;
        // Never in the middle of a UTF-8 sequence.
        while (cut < stderr_kept.size() &&
               (static_cast<unsigned char>(stderr_kept[cut]) & 0xC0U) == 0x80U) {
            ++cut;
        }
        // A cut that lands at the start of a line keeps that line whole.
        if (cut > 0 && stderr_kept[cut - 1] != '\n') {
            const auto newline = stderr_kept.find('\n', cut);
            cut = newline == std::string::npos ? cut : newline + 1;
        }
        stderr_kept.erase(0, cut);
    }

    // Every line arrives before the end, unless JS frees the stream while it reads one.
    void on_exit(int status, std::optional<std::string> error) {
        if (auto last = out.finish()) {
            events.emit("lines", Value(std::move(*last)));
        }
        if (*freed) {
            return;
        }
        if (auto last = err.finish()) {
            keep_stderr(*last);
        }
        events.emit("ended", Value::object({
                                 {"error", error ? Value(std::move(*error)) : Value()},
                                 {"status", status},
                                 {"stderr", std::move(stderr_kept)},
                             }));
    }
};

} // namespace

std::unique_ptr<ProcessStream> ProcessStream::start(core::ProcessExecutor& executor,
                                                    std::vector<std::string> argv,
                                                    core::StringPairs env, bool input,
                                                    EventEmitter events) {
    auto flow = std::make_shared<Flow>();
    flow->program = argv.front();
    flow->events = std::move(events);
    core::ProcessSpec spec{.argv = std::move(argv), .env = std::move(env), .stdin_pipe = input};
    auto process = executor.spawn(
        spec, {.on_stdout = [flow](std::string_view chunk) { flow->on_stdout(chunk); },
               .on_stderr = [flow](std::string_view chunk) { flow->on_stderr(chunk); },
               .on_exit =
                   [flow](int status, std::optional<std::string> error) {
                       flow->on_exit(status, std::move(error));
                   }});
    return std::unique_ptr<ProcessStream>(new ProcessStream(std::move(process), flow->freed));
}

ProcessStream::~ProcessStream() {
    *freed_ = true;
}

} // namespace lunebar::bridge
