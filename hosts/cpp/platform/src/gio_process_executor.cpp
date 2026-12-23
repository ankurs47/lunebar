#include "lunebar/platform/gio_process_executor.hpp"

#include "lunebar/core/error.hpp"
#include "lunebar/core/text.hpp"
#include "lunebar/platform/gio_call.hpp"

#include <giomm/inputstream.h>
#include <giomm/outputstream.h>
#include <giomm/subprocess.h>
#include <giomm/subprocesslauncher.h>
#include <glibmm/bytes.h>
#include <glibmm/spawn.h>

#include <csignal>
#include <deque>
#include <format>
#include <memory>

namespace lunebar::platform {

using core::ProcessCallbacks;
using core::ProcessSpec;

namespace {

constexpr gsize kChunk = gsize{64} * 1024;

Glib::RefPtr<Gio::Subprocess> launch(const ProcessSpec& spec, bool pipe_stdin,
                                     const core::StringPairs& child_env) {
    if (spec.argv.empty()) {
        throw core::Error::invalid_argument("argv is empty");
    }
    auto flags = Gio::Subprocess::Flags::STDOUT_PIPE | Gio::Subprocess::Flags::STDERR_PIPE;
    if (pipe_stdin) {
        flags |= Gio::Subprocess::Flags::STDIN_PIPE;
    }
    auto launcher = Gio::SubprocessLauncher::create(flags);
    if (!spec.inherit_env) {
        launcher->set_environ({});
    } else {
        for (const auto& [name, value] : child_env) {
            launcher->setenv(name, value, true);
        }
    }
    for (const auto& [name, value] : spec.env) {
        launcher->setenv(name, value, true);
    }
    if (spec.cwd) {
        launcher->set_cwd(*spec.cwd);
    }
    return launcher->spawn(spec.argv);
}

bool program_not_found(const Glib::Error& error) {
    return error.domain() == G_SPAWN_ERROR && error.code() == G_SPAWN_ERROR_NOENT;
}

int exit_status(const Glib::RefPtr<Gio::Subprocess>& process) {
    return process->get_if_signaled() ? 128 + process->get_term_sig() : process->get_exit_status();
}

/// What a child wrote, as valid UTF-8: bytes that are not become U+FFFD instead of failing the
/// call.
std::string lossy_text(const Glib::RefPtr<Glib::Bytes>& bytes) {
    if (!bytes) {
        return {};
    }
    gsize size = 0;
    const auto* data = static_cast<const char*>(bytes->get_data(size));
    return core::to_valid_utf8(std::string_view(data, size));
}

/// Kills the child when it goes out of scope; a child that has exited is left alone by GIO.
struct ChildGuard {
    Glib::RefPtr<Gio::Subprocess> process;
    explicit ChildGuard(Glib::RefPtr<Gio::Subprocess> child) : process(std::move(child)) {}
    ChildGuard(const ChildGuard&) = delete;
    ChildGuard& operator=(const ChildGuard&) = delete;
    ~ChildGuard() { process->force_exit(); }
};

/// Everything a running child's callbacks share, so a late GIO callback after the stream is
/// destroyed finds `closed` set and does nothing.
struct Session : std::enable_shared_from_this<Session> {
    Glib::RefPtr<Gio::Subprocess> process;
    Glib::RefPtr<Gio::Cancellable> cancellable = Gio::Cancellable::create();
    ProcessCallbacks callbacks;
    bool closed = false;
    int pending = 0; // stdout, stderr and the wait, until each is done
    std::optional<std::string> read_error;
    std::optional<int> status;
    std::deque<std::string> writes;
    bool writing = false;

    /// A child that cannot be started because its program is missing: posts the shell's "not
    /// found" on stderr, then exit 127, once the caller has its handle.
    void end_not_found(core::Scheduler& scheduler, const std::string& program) {
        scheduler.post([self = shared_from_this(), program] {
            if (self->closed) {
                return;
            }
            // Open while stderr is delivered: a handler that frees the stream ends it there.
            if (self->callbacks.on_stderr) {
                self->callbacks.on_stderr(std::format("{}: not found", program));
            }
            if (self->closed) {
                return;
            }
            self->closed = true;
            if (self->callbacks.on_exit) {
                self->callbacks.on_exit(127, std::nullopt);
            }
        });
    }

    /// Starts reading both pipes and waiting for the child to exit.
    void start() {
        pending = 3;
        read(process->get_stdout_pipe(), true);
        read(process->get_stderr_pipe(), false);
        process->wait_async([self = shared_from_this()](
                                Glib::RefPtr<Gio::AsyncResult>& result) { self->waited(result); },
                            cancellable);
    }

    void read(const Glib::RefPtr<Gio::InputStream>& input, bool is_stdout) {
        input->read_bytes_async(
            kChunk,
            [self = shared_from_this(), input, is_stdout](Glib::RefPtr<Gio::AsyncResult>& result) {
                self->chunk_read(input, is_stdout, result);
            },
            cancellable);
    }

    void chunk_read(const Glib::RefPtr<Gio::InputStream>& input, bool is_stdout,
                    Glib::RefPtr<Gio::AsyncResult>& result) {
        if (closed) {
            return;
        }
        try {
            const auto bytes = input->read_bytes_finish(result);
            if (bytes->get_size() == 0) {
                part_done();
                return;
            }
            gsize size = 0;
            const auto* data = static_cast<const char*>(bytes->get_data(size));
            auto& deliver = is_stdout ? callbacks.on_stdout : callbacks.on_stderr;
            if (deliver) {
                deliver(std::string_view(data, size));
            }
        } catch (const Glib::Error& error) {
            if (!closed && !read_error) {
                read_error = error.what();
            }
            part_done();
            return;
        }
        if (!closed) {
            read(input, is_stdout);
        }
    }

    void waited(Glib::RefPtr<Gio::AsyncResult>& result) {
        if (closed) {
            return;
        }
        try {
            process->wait_finish(result);
            status = exit_status(process);
        } catch (const Glib::Error& error) {
            read_error = read_error.value_or(error.what());
        }
        part_done();
    }

    void part_done() {
        if (closed || --pending > 0) {
            return;
        }
        closed = true;
        if (callbacks.on_exit) {
            callbacks.on_exit(status.value_or(1), std::move(read_error));
        }
    }

    void write_next() {
        if (writing || writes.empty() || closed) {
            return;
        }
        writing = true;
        const auto output = process->get_stdin_pipe();
        const auto& text = writes.front();
        output->write_all_async(
            text.data(), text.size(),
            [self = shared_from_this(), output](Glib::RefPtr<Gio::AsyncResult>& result) {
                self->written(output, result);
            },
            cancellable);
    }

    void written(const Glib::RefPtr<Gio::OutputStream>& output,
                 Glib::RefPtr<Gio::AsyncResult>& result) {
        writing = false;
        if (closed) {
            return;
        }
        try {
            gsize count = 0;
            output->write_all_finish(result, count);
        } catch (const Glib::Error&) {
            writes.clear(); // the child has gone: nothing more can be written
            return;
        }
        writes.pop_front();
        write_next();
    }
};

class GioProcessStream final : public core::ProcessStream {
public:
    explicit GioProcessStream(std::shared_ptr<Session> session) noexcept
        : session_(std::move(session)) {}

    ~GioProcessStream() override {
        if (session_) {
            session_->closed = true;
            session_->cancellable->cancel();
            if (session_->process) {
                session_->process->send_signal(SIGTERM);
            }
        }
    }

    void terminate() override { signal(SIGTERM); }
    void kill() override { signal(SIGKILL); }

    void write(std::string_view text) override {
        if (session_->process && session_->process->get_stdin_pipe() && !session_->closed) {
            session_->writes.emplace_back(text);
            session_->write_next();
        }
    }

private:
    void signal(int number) {
        if (session_->process && !session_->closed) {
            session_->process->send_signal(number);
        }
    }

    std::shared_ptr<Session> session_;
};

} // namespace

std::unique_ptr<core::ProcessStream> GioProcessExecutor::spawn(const ProcessSpec& spec,
                                                               ProcessCallbacks callbacks) {
    auto session = std::make_shared<Session>();
    session->callbacks = std::move(callbacks);
    try {
        session->process = launch(spec, spec.stdin_pipe, child_env_);
    } catch (const Glib::Error& error) {
        if (!program_not_found(error)) {
            throw error_from_glib(error);
        }
        session->end_not_found(scheduler_, spec.argv.front());
        return std::make_unique<GioProcessStream>(std::move(session));
    }
    session->start();
    return std::make_unique<GioProcessStream>(std::move(session));
}

void GioProcessExecutor::spawn_detached(const std::vector<std::string>& argv) {
    if (argv.empty()) {
        throw core::Error::invalid_argument("an empty command");
    }
    try {
        const auto flags =
            Gio::Subprocess::Flags::STDOUT_SILENCE | Gio::Subprocess::Flags::STDERR_SILENCE;
        auto launcher = Gio::SubprocessLauncher::create(flags);
        for (const auto& [name, value] : child_env_) {
            launcher->setenv(name, value, true);
        }
        auto process = launcher->spawn(argv);
        // The wait keeps the child's object alive until it exits, so it is reaped.
        process->wait_async([process](Glib::RefPtr<Gio::AsyncResult>&) {});
    } catch (const Glib::Error& error) {
        throw error_from_glib(error);
    }
}

core::Task<core::ProcessOutput>
GioProcessExecutor::run(ProcessSpec spec, std::chrono::milliseconds timeout, std::stop_token stop) {
    if (stop.stop_requested()) {
        throw core::Error::cancelled(); // before there is a child to kill
    }
    Glib::RefPtr<Gio::Subprocess> process;
    try {
        // Always a stdin pipe: GIO takes input only with one, and `communicate` closes it, so a
        // child given no input reads end-of-file.
        process = launch(spec, true, child_env_);
    } catch (const Glib::Error& error) {
        throw error_from_glib(error);
    }
    // Whatever ends this call (a stop, a timeout, the coroutine's destruction) leaves no child.
    const ChildGuard guard{process};
    const std::string input = spec.stdin_data.value_or("");
    auto output = co_await gio_call(
        scheduler_, timeout, std::move(stop),
        [process, input](const Gio::SlotAsyncReady& slot,
                         const Glib::RefPtr<Gio::Cancellable>& cancel) {
            // A call that is stopped or times out must not leave its child running.
            cancel->signal_cancelled().connect([process] { process->force_exit(); });
            // Bytes, not UTF-8 text: that API rejects output that is not valid UTF-8, and
            // truncates input at a NUL.
            process->communicate_async(Glib::Bytes::create(input.data(), input.size()), slot,
                                       cancel);
        },
        [process](const Glib::RefPtr<Gio::AsyncResult>& result) {
            core::ProcessOutput out;
            const auto [standard, error] = process->communicate_finish(result);
            out.stdout_text = lossy_text(standard);
            out.stderr_text = lossy_text(error);
            out.exit_code = exit_status(process);
            return out;
        });
    co_return output;
}

} // namespace lunebar::platform
