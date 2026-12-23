#include "lunebar/core/log.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/platform/gio_apps.hpp"
#include "lunebar/platform/gio_call.hpp"
#include "lunebar/platform/gio_file_watcher.hpp"
#include "lunebar/platform/gio_process_executor.hpp"
#include "lunebar/platform/gio_socket_connector.hpp"
#include "lunebar/platform/glib_owned.hpp"
#include "lunebar/platform/glib_scheduler.hpp"
#include "lunebar/platform/log_sink.hpp"
#include "lunebar/platform/posix_secret_files.hpp"
#include "lunebar/platform/soup_http_client.hpp"
#include "lunebar/platform/soup_websocket_client.hpp"

#include <giomm/error.h>
#include <giomm/init.h>
#include <giomm/subprocess.h>
#include <glib.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <libsoup/soup.h>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <thread>
#include <unistd.h>
#include <vector>

using namespace std::chrono_literals;
using namespace lunebar;
using core::Error;
using core::ErrorKind;
using core::Task;
using core::TaskScope;
using platform::GlibScheduler;

namespace {

/// A private main context made the thread default, so GIO callbacks land on it.
class TestContext {
public:
    TestContext() : context_((Gio::init(), Glib::MainContext::create())) {
        context_->push_thread_default();
    }
    ~TestContext() { context_->pop_thread_default(); }

    TestContext(const TestContext&) = delete;
    TestContext& operator=(const TestContext&) = delete;

    [[nodiscard]] const Glib::RefPtr<Glib::MainContext>& get() const { return context_; }

    /// Iterates the context until `done()` or `limit` passes. Returns whether `done()` held.
    bool pump(const std::function<bool()>& done, std::chrono::milliseconds limit = 2s) const {
        const auto deadline = std::chrono::steady_clock::now() + limit;
        while (!done()) {
            if (std::chrono::steady_clock::now() >= deadline) {
                return false;
            }
            context_->iteration(false);
            std::this_thread::sleep_for(1ms);
        }
        return true;
    }

    /// Kills `proc`, iterates until it is reaped, and releases it, so GLib finalizes the object
    /// before the test ends (a live child would otherwise show up as a leak).
    void reap(Glib::RefPtr<Gio::Subprocess>& proc) const {
        proc->force_exit();
        (void)pump([&proc] { return proc->get_identifier().empty(); });
        proc.reset();
        pump_for(10ms);
    }

    /// Iterates for `span` regardless, to let any late callback fire.
    void pump_for(std::chrono::milliseconds span) const {
        (void)pump([] { return false; }, span);
    }

private:
    Glib::RefPtr<Glib::MainContext> context_;
};

/// Lines `core::log` sent to GLib, captured by the process-wide writer (set once, before any log).
struct CapturedLine {
    GLogLevelFlags level;
    std::string domain;
    std::string message;
};

std::mutex& captured_mutex() {
    static std::mutex mutex;
    return mutex;
}

/// Callers hold `captured_mutex()`: GLib may log from any thread while the writer is installed.
std::vector<CapturedLine>& captured_logs() {
    static std::vector<CapturedLine> lines;
    return lines;
}

GLogWriterOutput capture_writer(GLogLevelFlags level, const GLogField* fields, gsize count,
                                [[maybe_unused]] gpointer user_data) {
    std::string domain;
    std::string message;
    for (gsize i = 0; i < count; ++i) {
        const std::string key = fields[i].key;
        const std::string value(
            static_cast<const char*>(fields[i].value),
            fields[i].length < 0
                ? std::char_traits<char>::length(static_cast<const char*>(fields[i].value))
                : static_cast<std::size_t>(fields[i].length));
        if (key == "GLIB_DOMAIN") {
            domain = value;
        } else if (key == "MESSAGE") {
            message = value;
        }
    }
    const std::scoped_lock lock(captured_mutex());
    captured_logs().push_back({level, domain, message});
    return G_LOG_WRITER_HANDLED;
}

/// GLib allows one writer per process, set before the first log: only the log test needs it.
void install_capture_writer() {
    static const bool installed = [] {
        g_log_set_writer_func(&capture_writer, nullptr, nullptr);
        return true;
    }();
    (void)installed;
}

/// A GIO call that waits for `proc` to exit. `finish_calls`, when given, counts `finish` runs.
auto wait_for(const Glib::RefPtr<Gio::Subprocess>& proc, GlibScheduler& sched,
              std::chrono::milliseconds timeout, std::stop_token stop,
              std::shared_ptr<int> finish_calls = nullptr) {
    return platform::gio_call(
        sched, timeout, std::move(stop),
        [proc](const Gio::SlotAsyncReady& slot, const Glib::RefPtr<Gio::Cancellable>& cancellable) {
            proc->wait_async(slot, cancellable);
        },
        [proc,
         finish_calls = std::move(finish_calls)](const Glib::RefPtr<Gio::AsyncResult>& result) {
            if (finish_calls) {
                ++*finish_calls;
            }
            proc->wait_finish(result);
        });
}

/// Runs `wait_for` and records the outcome: the exit status's success, or the error kind.
Task<void> wait_and_record(Glib::RefPtr<Gio::Subprocess> proc, GlibScheduler& sched,
                           std::chrono::milliseconds timeout, std::stop_token stop,
                           std::optional<bool>& finished, std::optional<ErrorKind>& failure,
                           std::shared_ptr<int> finish_calls = nullptr) {
    try {
        co_await wait_for(proc, sched, timeout, std::move(stop), std::move(finish_calls));
        finished = true;
    } catch (const Error& err) {
        failure = err.kind();
    }
}

Glib::RefPtr<Gio::Subprocess> sleeper(std::string seconds) {
    return Gio::Subprocess::create({"sleep", std::move(seconds)});
}

} // namespace

TEST_CASE("GlibScheduler runs posts before idles, fires timers, and cancels them",
          "[platform][scheduler]") {
    TestContext loop;
    GlibScheduler sched(loop.get());

    std::vector<std::string> order;
    (void)sched.idle(core::IdlePriority::Default, [&order] { order.emplace_back("idle"); });
    sched.post([&order] { order.emplace_back("post"); });
    REQUIRE(loop.pump([&order] { return order.size() == 2; }));
    REQUIRE(order == std::vector<std::string>{"post", "idle"});

    bool fired = false;
    bool cancelled_fired = false;
    (void)sched.after(10ms, [&fired] { fired = true; });
    const auto cancelled = sched.after(10ms, [&cancelled_fired] { cancelled_fired = true; });
    sched.cancel_timer(cancelled);
    sched.cancel_timer(cancelled); // cancelling twice is harmless
    REQUIRE(loop.pump([&fired] { return fired; }));
    loop.pump_for(30ms);
    REQUIRE_FALSE(cancelled_fired);
}

TEST_CASE("GlibScheduler idles run by priority and a cancelled one never runs",
          "[platform][scheduler]") {
    TestContext loop;
    GlibScheduler sched(loop.get());

    std::vector<std::string> order;
    (void)sched.idle(core::IdlePriority::Low, [&order] { order.emplace_back("low"); });
    const auto cancelled =
        sched.idle(core::IdlePriority::Default, [&order] { order.emplace_back("cancelled"); });
    (void)sched.idle(core::IdlePriority::BeforeDraw, [&order] { order.emplace_back("before"); });
    sched.cancel_timer(cancelled);
    REQUIRE(loop.pump([&order] { return order.size() == 2; }));
    loop.pump_for(30ms);
    REQUIRE(order == std::vector<std::string>{"before", "low"});
}

TEST_CASE("GlibScheduler::post is thread-safe and a failing job does not escape",
          "[platform][scheduler]") {
    TestContext loop;
    GlibScheduler sched(loop.get());

    std::atomic<int> ran{0};
    std::jthread worker([&sched, &ran] { // joins on a failed REQUIRE too
        for (int i = 0; i < 50; ++i) {
            sched.post([&ran] { ++ran; });
        }
    });
    // Dispatching while the worker still posts, so TSan sees the two sides race for real.
    REQUIRE(loop.pump([&ran] { return ran >= 10; }));
    worker.join();
    sched.post([] { throw Error::failed("job failed"); });
    sched.post([&ran] { ++ran; });
    REQUIRE(loop.pump([&ran] { return ran == 51; }));
}

TEST_CASE("destroying GlibScheduler cancels its timers", "[platform][scheduler]") {
    TestContext loop;
    bool fired = false;
    {
        GlibScheduler sched(loop.get());
        (void)sched.after(10ms, [&fired] { fired = true; });
    }
    loop.pump_for(40ms);
    REQUIRE_FALSE(fired);
}

TEST_CASE("core coroutines run on GlibScheduler", "[platform][scheduler]") {
    TestContext loop;
    GlibScheduler sched(loop.get());
    TaskScope scope;

    bool slept = false;
    scope.spawn([](GlibScheduler& s, std::stop_token st, bool& out) -> Task<void> {
        co_await core::sleep_for(s, 15ms, std::move(st));
        out = true;
    }(sched, scope.stop_token(), slept));
    REQUIRE(loop.pump([&slept] { return slept; }));

    std::optional<ErrorKind> failure;
    scope.spawn(
        [](GlibScheduler& s, std::stop_token st, std::optional<ErrorKind>& out) -> Task<void> {
            try {
                co_await core::within(s, 15ms, std::move(st), [&s](const std::stop_token& child) {
                    return core::sleep_for(s, 5s, child);
                });
            } catch (const Error& err) {
                out = err.kind();
            }
        }(sched, scope.stop_token(), failure));
    REQUIRE(loop.pump([&failure] { return failure.has_value(); }));
    REQUIRE(failure == ErrorKind::TimedOut);
    REQUIRE(scope.active_count() == 0);
}

TEST_CASE("gio_call returns the finished result", "[platform][gio_call]") {
    TestContext loop;
    GlibScheduler sched(loop.get());
    TaskScope scope;

    std::optional<bool> finished;
    std::optional<ErrorKind> failure;
    auto proc = Gio::Subprocess::create({"true"});
    auto finish_calls = std::make_shared<int>(0);
    scope.spawn(
        wait_and_record(proc, sched, 2s, scope.stop_token(), finished, failure, finish_calls));
    REQUIRE(loop.pump([&] { return finished || failure; }));
    REQUIRE_FALSE(failure);
    REQUIRE(finished == true);
    REQUIRE(*finish_calls == 1);
    loop.reap(proc);
}

TEST_CASE("gio_call cancels the GIO call when stopped", "[platform][gio_call]") {
    TestContext loop;
    GlibScheduler sched(loop.get());
    TaskScope scope;

    std::optional<bool> finished;
    std::optional<ErrorKind> failure;
    auto proc = sleeper("5");
    auto finish_calls = std::make_shared<int>(0);
    scope.spawn(
        wait_and_record(proc, sched, 2s, scope.stop_token(), finished, failure, finish_calls));
    REQUIRE_FALSE(finished);

    scope.request_stop();
    REQUIRE(loop.pump([&] { return failure.has_value(); }));
    REQUIRE(failure == ErrorKind::Cancelled);
    loop.reap(proc); // GIO's own cancelled callback arrives here: finish must not run for it
    REQUIRE(*finish_calls == 0);
}

TEST_CASE("gio_call times out and cancels the GIO call", "[platform][gio_call]") {
    TestContext loop;
    GlibScheduler sched(loop.get());
    TaskScope scope;

    std::optional<bool> finished;
    std::optional<ErrorKind> failure;
    auto proc = sleeper("5");
    auto finish_calls = std::make_shared<int>(0);
    scope.spawn(
        wait_and_record(proc, sched, 30ms, scope.stop_token(), finished, failure, finish_calls));
    REQUIRE(loop.pump([&] { return failure.has_value(); }));
    REQUIRE(failure == ErrorKind::TimedOut);
    REQUIRE_FALSE(finished);
    loop.reap(proc);
    REQUIRE(*finish_calls == 0);
}

TEST_CASE("gio_call ignores a late callback after the coroutine is destroyed",
          "[platform][gio_call]") {
    TestContext loop;
    GlibScheduler sched(loop.get());
    auto proc = sleeper("5");

    std::optional<bool> finished;
    std::optional<ErrorKind> failure;
    auto finish_calls = std::make_shared<int>(0);
    {
        TaskScope scope;
        scope.spawn(
            wait_and_record(proc, sched, 2s, scope.stop_token(), finished, failure, finish_calls));
        // Destroying the scope destroys the suspended coroutine while the GIO call is in flight.
    }
    proc->force_exit();
    loop.pump_for(100ms); // the cancelled/exit callbacks arrive now; they must be ignored
    REQUIRE_FALSE(finished);
    REQUIRE_FALSE(failure);
    REQUIRE(*finish_calls == 0);
    loop.reap(proc);
}

TEST_CASE("gio_call fails fast when already stopped", "[platform][gio_call]") {
    TestContext loop;
    GlibScheduler sched(loop.get());
    TaskScope scope;
    scope.request_stop();

    std::optional<bool> finished;
    std::optional<ErrorKind> failure;
    auto proc = sleeper("5");
    scope.spawn(wait_and_record(proc, sched, 2s, scope.stop_token(), finished, failure));
    loop.pump_for(10ms);
    REQUIRE_FALSE(finished);
    REQUIRE(failure == ErrorKind::Cancelled);
    REQUIRE(scope.active_count() == 0);
    loop.reap(proc);
}

TEST_CASE("GLib log sink forwards core logs with the target as domain", "[platform][log]") {
    install_capture_writer();
    platform::install_glib_log_sink();
    {
        const std::scoped_lock lock(captured_mutex());
        captured_logs().clear();
    }

    core::log_warn("network", "link {} is down", "wlan0");
    core::log_error("audio", "device lost");
    core::log_info("app", "ready");

    const std::scoped_lock lock(captured_mutex());
    REQUIRE(captured_logs().size() == 3);
    REQUIRE(captured_logs()[0].domain == "network");
    REQUIRE(captured_logs()[0].message == "link wlan0 is down");
    REQUIRE(captured_logs()[0].level == G_LOG_LEVEL_WARNING);
    // Error maps to CRITICAL: G_LOG_LEVEL_ERROR would abort the process.
    REQUIRE(captured_logs()[1].level == G_LOG_LEVEL_CRITICAL);
    REQUIRE(captured_logs()[2].level == G_LOG_LEVEL_MESSAGE);
    core::set_log_sink(nullptr);
}

TEST_CASE("error_from_glib maps GIO error codes", "[platform][gio_call]") {
    const Gio::Error cancelled(Gio::Error::CANCELLED, "x");
    const Gio::Error timed_out(Gio::Error::TIMED_OUT, "x");
    const Gio::Error other(Gio::Error::NOT_FOUND, "x");
    REQUIRE(platform::error_from_glib(cancelled).kind() == ErrorKind::Cancelled);
    REQUIRE(platform::error_from_glib(timed_out).kind() == ErrorKind::TimedOut);
    REQUIRE(platform::error_from_glib(other).kind() == ErrorKind::Failed);
}

TEST_CASE("gio_call carries a value and translates a throwing start", "[platform][gio_call]") {
    TestContext loop;
    GlibScheduler sched(loop.get());
    TaskScope scope;

    std::optional<int> value;
    std::optional<ErrorKind> failure;
    auto proc = Gio::Subprocess::create({"true"});
    scope.spawn([](Glib::RefPtr<Gio::Subprocess> p, GlibScheduler& s, std::optional<int>& out,
                   std::optional<ErrorKind>& err) -> Task<void> {
        try {
            out = co_await platform::gio_call(
                s, 2s, std::stop_token{},
                [p](const Gio::SlotAsyncReady& slot, const Glib::RefPtr<Gio::Cancellable>& c) {
                    p->wait_async(slot, c);
                },
                [p](const Glib::RefPtr<Gio::AsyncResult>& r) {
                    p->wait_finish(r);
                    return 42;
                });
            // A `start` that throws at once surfaces as a core::Error.
            co_await platform::gio_call(
                s, 2s, std::stop_token{},
                [](const Gio::SlotAsyncReady&, const Glib::RefPtr<Gio::Cancellable>&) {
                    throw Gio::Error(Gio::Error::NOT_FOUND, "no such thing");
                },
                [](const Glib::RefPtr<Gio::AsyncResult>&) {});
        } catch (const Error& e) {
            err = e.kind();
        }
    }(proc, sched, value, failure));
    REQUIRE(loop.pump([&] { return failure.has_value(); }));
    REQUIRE(value == 42);
    REQUIRE(failure == ErrorKind::Failed);
    loop.reap(proc);
}

namespace {

struct Captured {
    std::string out;
    std::string err;
    std::optional<int> status;
    std::optional<std::string> error;
    int exits = 0;

    core::ProcessCallbacks callbacks() {
        return {.on_stdout = [this](std::string_view text) { out += text; },
                .on_stderr = [this](std::string_view text) { err += text; },
                .on_exit =
                    [this](int code, std::optional<std::string> failure) {
                        status = code;
                        error = std::move(failure);
                        ++exits;
                    }};
    }
};

Task<void> run_and_record(platform::GioProcessExecutor& executor, core::ProcessSpec spec,
                          std::chrono::milliseconds timeout, std::stop_token stop,
                          std::optional<core::ProcessOutput>& output,
                          std::optional<ErrorKind>& failure) {
    try {
        output = co_await executor.run(std::move(spec), timeout, std::move(stop));
    } catch (const Error& error) {
        failure = error.kind();
    }
}

} // namespace

TEST_CASE("a spawned child's output, stderr and exit status arrive in order",
          "[platform][process]") {
    TestContext loop;
    GlibScheduler sched(loop.get());
    platform::GioProcessExecutor executor(sched);

    Captured seen;
    const auto stream = executor.spawn(
        {.argv = {"sh", "-c", "printf 'a\\nb'; echo oops >&2; exit 3"}}, seen.callbacks());
    REQUIRE(loop.pump([&] { return seen.exits > 0; }));
    CHECK(seen.out == "a\nb");
    CHECK(seen.err == "oops\n");
    CHECK(seen.status == 3);
    CHECK_FALSE(seen.error);
    loop.pump_for(20ms);
    CHECK(seen.exits == 1);
}

TEST_CASE("a child gets the environment the executor was given, under its own spec's",
          "[platform][process]") {
    TestContext loop;
    GlibScheduler sched(loop.get());
    platform::GioProcessExecutor executor(
        sched, {{"LUNEBAR_TEST_THEME", "dark"}, {"LUNEBAR_TEST_OTHER", "kept"}});

    Captured seen;
    const auto stream = executor.spawn(
        {.argv = {"sh", "-c", R"(printf '%s %s' "$LUNEBAR_TEST_THEME" "$LUNEBAR_TEST_OTHER")"},
         .env = {{"LUNEBAR_TEST_OTHER", "own"}}},
        seen.callbacks());
    REQUIRE(loop.pump([&] { return seen.exits > 0; }));
    CHECK(seen.out == "dark own");
}

TEST_CASE("a child that asked for a clean environment gets none of the executor's",
          "[platform][process]") {
    TestContext loop;
    GlibScheduler sched(loop.get());
    platform::GioProcessExecutor executor(sched, {{"LUNEBAR_TEST_THEME", "dark"}});

    Captured seen;
    const auto stream = executor.spawn(
        {.argv = {"/bin/sh", "-c", R"(printf '[%s]' "$LUNEBAR_TEST_THEME")"}, .inherit_env = false},
        seen.callbacks());
    REQUIRE(loop.pump([&] { return seen.exits > 0; }));
    CHECK(seen.out == "[]");
}

TEST_CASE("a program that is not found ends at once with status 127", "[platform][process]") {
    TestContext loop;
    GlibScheduler sched(loop.get());
    platform::GioProcessExecutor executor(sched);

    Captured seen;
    const auto stream = executor.spawn({.argv = {"/no/such/program"}}, seen.callbacks());
    CHECK(seen.exits == 0); // after the caller has its handle
    REQUIRE(loop.pump([&] { return seen.exits > 0; }));
    CHECK(seen.status == 127);
    CHECK(seen.err == "/no/such/program: not found");
    CHECK_THROWS_AS(executor.spawn({.argv = {}}, {}), Error);
}

TEST_CASE("a child with a stdin pipe gets what is written, in order", "[platform][process]") {
    TestContext loop;
    GlibScheduler sched(loop.get());
    platform::GioProcessExecutor executor(sched);

    Captured seen;
    const auto stream =
        executor.spawn({.argv = {"head", "-n", "2"}, .stdin_pipe = true}, seen.callbacks());
    stream->write("one\n");
    stream->write("two\n");
    REQUIRE(loop.pump([&] { return seen.exits > 0; }));
    CHECK(seen.out == "one\ntwo\n");
    CHECK(seen.status == 0);
}

TEST_CASE("a child without a stdin pipe reads nothing, and a signal is 128 + the number",
          "[platform][process]") {
    TestContext loop;
    GlibScheduler sched(loop.get());
    platform::GioProcessExecutor executor(sched);

    Captured empty;
    const auto cat = executor.spawn({.argv = {"cat"}}, empty.callbacks());
    REQUIRE(loop.pump([&] { return empty.exits > 0; }));
    CHECK(empty.out.empty());
    CHECK(empty.status == 0);

    Captured killed;
    const auto stream = executor.spawn({.argv = {"sleep", "5"}}, killed.callbacks());
    stream->terminate();
    REQUIRE(loop.pump([&] { return killed.exits > 0; }));
    CHECK(killed.status == 128 + 15);
}

TEST_CASE("destroying a stream stops the child and reports nothing", "[platform][process]") {
    TestContext loop;
    GlibScheduler sched(loop.get());
    platform::GioProcessExecutor executor(sched);

    Captured seen;
    auto stream = executor.spawn({.argv = {"sleep", "5"}}, seen.callbacks());
    stream.reset();
    loop.pump_for(100ms);
    CHECK(seen.exits == 0);
}

TEST_CASE("run buffers a child's output, and a stop or timeout kills it", "[platform][process]") {
    TestContext loop;
    GlibScheduler sched(loop.get());
    platform::GioProcessExecutor executor(sched);
    TaskScope scope;

    std::optional<core::ProcessOutput> output;
    std::optional<ErrorKind> failure;
    scope.spawn(run_and_record(
        executor, {.argv = {"sh", "-c", "cat; echo err >&2; exit 2"}, .stdin_data = "in\n"}, 2s,
        scope.stop_token(), output, failure));
    REQUIRE(loop.pump([&] { return output || failure; }));
    REQUIRE(output);
    CHECK(output->stdout_text == "in\n");
    CHECK(output->stderr_text == "err\n");
    CHECK(output->exit_code == 2);

    output.reset();
    scope.spawn(run_and_record(executor, {.argv = {"sleep", "5"}}, 50ms, scope.stop_token(), output,
                               failure));
    REQUIRE(loop.pump([&] { return output || failure; }));
    CHECK(failure == ErrorKind::TimedOut);
}

TEST_CASE("run without input returns the child's output, with end-of-file on stdin",
          "[platform][process]") {
    TestContext loop;
    GlibScheduler sched(loop.get());
    platform::GioProcessExecutor executor(sched);
    TaskScope scope;

    std::optional<core::ProcessOutput> output;
    std::optional<ErrorKind> failure;
    scope.spawn(run_and_record(executor, {.argv = {"sh", "-c", "cat; echo done"}}, 2s,
                               scope.stop_token(), output, failure));
    REQUIRE(loop.pump([&] { return output || failure; }));
    REQUIRE(output);
    CHECK(output->stdout_text == "done\n");
}

TEST_CASE("run returns output that is not UTF-8, lossily, and input with a NUL whole",
          "[platform][process]") {
    TestContext loop;
    GlibScheduler sched(loop.get());
    platform::GioProcessExecutor executor(sched);
    TaskScope scope;

    std::optional<core::ProcessOutput> output;
    std::optional<ErrorKind> failure;
    // Latin-1 on stdout and stderr, then what was read on stdin counted in bytes.
    scope.spawn(
        run_and_record(executor,
                       {.argv = {"sh", "-c", "printf 'calf\\351'; printf 'bad\\377' >&2; wc -c"},
                        .stdin_data = std::string("a\0b", 3)},
                       2s, scope.stop_token(), output, failure));
    REQUIRE(loop.pump([&] { return output || failure; }));
    REQUIRE(output);
    CHECK(output->stdout_text.starts_with("calf\xEF\xBF\xBD"));
    CHECK(output->stdout_text.contains('3'));
    CHECK(output->stderr_text == "bad\xEF\xBF\xBD");
}

TEST_CASE("run that is stopped before it starts launches nothing", "[platform][process]") {
    TestContext loop;
    GlibScheduler sched(loop.get());
    platform::GioProcessExecutor executor(sched);
    TaskScope scope;
    const auto marker =
        std::filesystem::temp_directory_path() / ("lunebar-stopped-" + std::to_string(::getpid()));
    std::filesystem::remove(marker);

    std::stop_source stopped;
    stopped.request_stop();
    std::optional<core::ProcessOutput> output;
    std::optional<ErrorKind> failure;
    scope.spawn(run_and_record(executor, {.argv = {"touch", marker.string()}}, 2s,
                               stopped.get_token(), output, failure));
    REQUIRE(loop.pump([&] { return output || failure; }));
    CHECK(failure == ErrorKind::Cancelled);
    loop.pump_for(100ms);
    CHECK_FALSE(std::filesystem::exists(marker));
}

TEST_CASE("a handler that frees the stream during stderr ends it without an exit",
          "[platform][process]") {
    TestContext loop;
    GlibScheduler sched(loop.get());
    platform::GioProcessExecutor executor(sched);

    std::unique_ptr<core::ProcessStream> stream;
    int exits = 0;
    stream = executor.spawn({.argv = {"/no/such/program"}},
                            {.on_stdout = nullptr,
                             .on_stderr = [&](std::string_view) { stream.reset(); },
                             .on_exit = [&](int, const std::optional<std::string>&) { ++exits; }});
    loop.pump_for(100ms);
    CHECK(stream == nullptr);
    CHECK(exits == 0);
}

TEST_CASE("a file watch reports a save once, after its events settle", "[platform][files]") {
    TestContext loop;
    GlibScheduler sched(loop.get());
    platform::GioFileWatcher watcher(sched);
    const auto dir = std::filesystem::temp_directory_path() / "lunebar-watch-test";
    std::filesystem::create_directories(dir);
    const auto file = (dir / "style.css").string();
    std::filesystem::remove(file);

    int changes = 0;
    {
        const auto watch = watcher.watch(file, [&changes] { ++changes; });
        std::ofstream(file) << "a"; // the file does not exist yet
        std::ofstream(file, std::ios::app) << "b";
        REQUIRE(loop.pump([&changes] { return changes > 0; }));
        loop.pump_for(3 * platform::GioFileWatcher::kSettle);
        CHECK(changes == 1);
    }

    // Stopped: a later save reports nothing, even one whose events were already on their way.
    changes = 0;
    {
        const auto watch = watcher.watch(file, [&changes] { ++changes; });
        std::ofstream(file, std::ios::app) << "c";
        loop.pump_for(10ms);
    }
    loop.pump_for(3 * platform::GioFileWatcher::kSettle);
    CHECK(changes == 0);
    std::filesystem::remove_all(dir);
}

TEST_CASE("a file watch handler can free its own watch", "[platform][files]") {
    TestContext loop;
    GlibScheduler sched(loop.get());
    platform::GioFileWatcher watcher(sched);
    const auto dir = std::filesystem::temp_directory_path() / "lunebar-watch-free-test";
    std::filesystem::create_directories(dir);
    const auto file = (dir / "style.css").string();
    std::ofstream(file) << "a";

    // What JS does when a changed config re-creates its watches: the closure running is freed.
    std::unique_ptr<core::FileWatch> watch;
    int changes = 0;
    std::string captured(1000, 'x'); // so a freed closure's storage is not silently harmless
    watch = watcher.watch(file, [&watch, &changes, captured] {
        watch.reset();
        ++changes;
        CHECK(captured.size() == 1000);
    });
    std::ofstream(file, std::ios::app) << "b";
    REQUIRE(loop.pump([&changes] { return changes > 0; }));
    loop.pump_for(3 * platform::GioFileWatcher::kSettle);
    CHECK(changes == 1);
    CHECK(watch == nullptr);
    std::filesystem::remove_all(dir);
}

namespace {

/// A listening Unix socket in a directory of its own.
struct Listener {
    Listener() : dir(std::filesystem::temp_directory_path() / "lunebar-socket-test") {
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir);
        path = (dir / "s.sock").string();
        fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        path.copy(static_cast<char*>(address.sun_path), sizeof(address.sun_path) - 1);
        REQUIRE(::bind(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0);
        REQUIRE(::listen(fd, 1) == 0);
    }
    ~Listener() {
        ::close(fd);
        std::filesystem::remove_all(dir);
    }
    Listener(const Listener&) = delete;
    Listener& operator=(const Listener&) = delete;

    std::filesystem::path dir;
    std::string path;
    int fd = -1;
};

} // namespace

TEST_CASE("a socket connects, reads what the peer sends, and ends when it closes",
          "[platform][socket]") {
    TestContext loop;
    GlibScheduler sched(loop.get());
    platform::GioSocketConnector connector(sched);
    Listener listener;

    std::optional<std::optional<std::string>> ready;
    std::string received;
    std::optional<std::optional<std::string>> ended;
    const auto connection = connector.connect(
        listener.path,
        {.on_ready = [&ready](std::optional<std::string> e) { ready = std::move(e); },
         .on_data = [&received](std::string_view chunk) { received += chunk; },
         .on_end = [&ended](std::optional<std::string> e) { ended = std::move(e); }});
    REQUIRE(loop.pump([&ready] { return ready.has_value(); }));
    CHECK_FALSE(ready->has_value());

    const int peer = ::accept(listener.fd, nullptr, nullptr);
    REQUIRE(peer >= 0);
    REQUIRE(::write(peer, "hello\nwor", 9) == 9);
    REQUIRE(loop.pump([&received] { return received.size() == 9; }));
    CHECK(received == "hello\nwor");
    CHECK_FALSE(ended);
    ::close(peer);
    REQUIRE(loop.pump([&ended] { return ended.has_value(); }));
    CHECK_FALSE(ended->has_value());
}

TEST_CASE("a socket sends what is written, in order, even before it is connected",
          "[platform][socket]") {
    TestContext loop;
    GlibScheduler sched(loop.get());
    platform::GioSocketConnector connector(sched);
    Listener listener;

    std::optional<std::optional<std::string>> ready;
    auto connection = connector.connect(
        listener.path,
        {.on_ready = [&ready](std::optional<std::string> e) { ready = std::move(e); },
         .on_data = [](std::string_view) {},
         .on_end = [](const std::optional<std::string>&) {}});
    connection->write("ping\n"); // waits for the connection
    REQUIRE(loop.pump([&ready] { return ready.has_value(); }));
    connection->write("pong\n");

    const int peer = ::accept(listener.fd, nullptr, nullptr);
    REQUIRE(peer >= 0);
    std::string got;
    REQUIRE(loop.pump([&] {
        std::array<char, 64> buffer{};
        const auto count = ::recv(peer, buffer.data(), buffer.size(), MSG_DONTWAIT);
        if (count > 0) {
            got.append(buffer.data(), static_cast<std::size_t>(count));
        }
        return got.size() >= 10;
    }));
    CHECK(got == "ping\npong\n");
    ::close(peer);
    // The cancelled read finishes on the loop; stopping before that leaks it.
    connection.reset();
    loop.pump_for(50ms);
}

namespace {

/// A directory of secret files, removed with it.
struct SecretDir {
    SecretDir() : dir(std::filesystem::temp_directory_path() / "lunebar-secret-files-test") {
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir);
    }
    ~SecretDir() { std::filesystem::remove_all(dir); }
    SecretDir(const SecretDir&) = delete;
    SecretDir& operator=(const SecretDir&) = delete;

    [[nodiscard]] std::filesystem::path write(const std::string& name, const std::string& text,
                                              std::filesystem::perms mode) const {
        const auto path = dir / name;
        std::ofstream(path) << text;
        std::filesystem::permissions(path, mode, std::filesystem::perm_options::replace);
        return path;
    }

    std::filesystem::path dir;
};

constexpr auto kOwnerOnly =
    std::filesystem::perms::owner_read | std::filesystem::perms::owner_write;

} // namespace

TEST_CASE("secret files are read as they are when only their owner can read them",
          "[platform][secrets]") {
    const SecretDir dir;
    platform::PosixSecretFiles files;
    CHECK(files.read(dir.write("a", "hunter2\r\n", kOwnerOnly)) ==
          std::optional<std::string>("hunter2\r\n"));
    CHECK(files.read(dir.write("empty", "", kOwnerOnly)) == std::optional<std::string>(""));
    CHECK_FALSE(files.read(dir.dir / "missing"));
}

TEST_CASE("a secret file others can read is refused without its value", "[platform][secrets]") {
    const SecretDir dir;
    platform::PosixSecretFiles files;
    const auto path =
        dir.write("loose", "hunter2", kOwnerOnly | std::filesystem::perms::group_read);
    try {
        (void)files.read(path);
        FAIL("a group-readable file was read");
    } catch (const Error& error) {
        CHECK_THAT(error.what(),
                   Catch::Matchers::ContainsSubstring("is readable by others (mode 640)"));
        CHECK_THAT(error.what(), !Catch::Matchers::ContainsSubstring("hunter2"));
    }
}

TEST_CASE("a secret file that is not UTF-8 is refused without its value", "[platform][secrets]") {
    const SecretDir dir;
    platform::PosixSecretFiles files;
    const auto path = dir.write("latin1", "calf\xE9", kOwnerOnly);
    try {
        (void)files.read(path);
        FAIL("a file that is not UTF-8 was read");
    } catch (const Error& error) {
        CHECK_THAT(error.what(), Catch::Matchers::ContainsSubstring("not valid UTF-8"));
        CHECK_THAT(error.what(), !Catch::Matchers::ContainsSubstring("calf"));
    }
}

TEST_CASE("a FIFO is refused at once, not waited for", "[platform][secrets]") {
    const SecretDir dir;
    platform::PosixSecretFiles files;
    const auto path = dir.dir / "pipe";
    REQUIRE(::mkfifo(path.c_str(), 0600) == 0);
    const auto start = std::chrono::steady_clock::now();
    CHECK_THROWS_AS(files.read(path), Error);
    CHECK(std::chrono::steady_clock::now() - start < 2s);
}

TEST_CASE("the installed apps are read as plain entries", "[platform][apps]") {
    TestContext loop;
    platform::GioAppSource source;
    for (const auto& entry : source.read()) {
        CHECK_FALSE(entry.id.empty());
        CHECK_FALSE(entry.id.ends_with(".desktop"));
        CHECK_FALSE(entry.icon.value_or("x").empty());
    }
}

TEST_CASE("an app that is not installed is an error to start", "[platform][apps]") {
    TestContext loop;
    platform::GioAppLauncher launcher;
    CHECK_THROWS_AS(launcher.launch("lunebar-test-no-such-app", std::nullopt), Error);
    CHECK_THROWS_AS(launcher.launch("lunebar-test-no-such-app", "new-window"), Error);
}

TEST_CASE("an app change watcher stops reporting once it is destroyed", "[platform][apps]") {
    TestContext loop;
    int changes = 0;
    // GIO's own monitor for this context, told by hand that the apps changed.
    const auto monitor = Gio::AppInfoMonitor::get();
    {
        const platform::AppChangeWatcher watcher([&changes] { ++changes; });
        g_signal_emit_by_name(monitor->gobj(), "changed");
        CHECK(changes == 1);
    }
    g_signal_emit_by_name(monitor->gobj(), "changed");
    loop.pump_for(20ms);
    CHECK(changes == 1);
}

TEST_CASE("a socket that cannot connect says why, and nothing else", "[platform][socket]") {
    TestContext loop;
    GlibScheduler sched(loop.get());
    platform::GioSocketConnector connector(sched);

    std::optional<std::optional<std::string>> ready;
    int others = 0;
    const auto connection = connector.connect(
        "/no/such/dir/x.sock",
        {.on_ready = [&ready](std::optional<std::string> e) { ready = std::move(e); },
         .on_data = [&others](std::string_view) { ++others; },
         .on_end = [&others](const std::optional<std::string>&) { ++others; }});
    REQUIRE(loop.pump([&ready] { return ready.has_value(); }));
    CHECK(ready->has_value());
    loop.pump_for(20ms);
    CHECK(others == 0);
}

TEST_CASE("a destroyed socket connection reports nothing more", "[platform][socket]") {
    TestContext loop;
    GlibScheduler sched(loop.get());
    platform::GioSocketConnector connector(sched);
    Listener listener;

    int reports = 0;
    {
        const auto connection = connector.connect(
            listener.path,
            {.on_ready = [&reports](const std::optional<std::string>&) { ++reports; },
             .on_data = [&reports](std::string_view) { ++reports; },
             .on_end = [&reports](const std::optional<std::string>&) { ++reports; }});
        REQUIRE(loop.pump([&reports] { return reports == 1; }));
    }
    const int peer = ::accept(listener.fd, nullptr, nullptr);
    REQUIRE(peer >= 0);
    // The client has closed: the write may fail, and nothing must reach the callbacks either way.
    (void)::send(peer, "late\n", 5, MSG_NOSIGNAL);
    ::close(peer);
    loop.pump_for(50ms);
    CHECK(reports == 1);
}

namespace {

/// A libsoup server on a free local port, answering `/echo`, `/limited`, `/stall` and `/etag`.
class LocalServer {
public:
    LocalServer() : server_(soup_server_new(nullptr, nullptr)) {
        soup_server_add_handler(server_, "/echo", &LocalServer::echo, nullptr, nullptr);
        soup_server_add_handler(server_, "/limited", &LocalServer::limited, nullptr, nullptr);
        soup_server_add_handler(server_, "/stall", &LocalServer::stall, nullptr, nullptr);
        soup_server_add_websocket_handler(server_, "/ws", nullptr, nullptr, &LocalServer::socket,
                                          this, nullptr);
        platform::OwnedError error;
        const bool listening = soup_server_listen_local(server_, 0, SOUP_SERVER_LISTEN_IPV4_ONLY,
                                                        std::out_ptr(error)) != FALSE;
        INFO((error ? error->message : "no error"));
        REQUIRE(listening);
        GSList* uris = soup_server_get_uris(server_);
        port_ = static_cast<guint>(g_uri_get_port(static_cast<GUri*>(uris->data)));
        g_slist_free_full(uris, reinterpret_cast<GDestroyNotify>(g_uri_unref));
    }
    ~LocalServer() {
        soup_server_disconnect(server_);
        // Peers whose clients have not closed yet: `soup_server_disconnect` leaves an upgraded
        // connection alone, so each is closed and released here, not left for a "closed" that may
        // not come before the test ends.
        for (auto* peer : peers_) {
            g_signal_handlers_disconnect_by_data(peer, this);
            if (soup_websocket_connection_get_state(peer) == SOUP_WEBSOCKET_STATE_OPEN) {
                soup_websocket_connection_close(peer, 1000, nullptr);
            }
            g_object_unref(peer);
        }
        g_object_unref(server_);
    }
    LocalServer(const LocalServer&) = delete;
    LocalServer& operator=(const LocalServer&) = delete;

    [[nodiscard]] std::string url(const std::string& path) const {
        return "http://127.0.0.1:" + std::to_string(port_) + path;
    }

private:
    static void echo(SoupServer* /*unused*/, SoupServerMessage* message, const char* /*unused*/,
                     GHashTable* /*unused*/, gpointer /*unused*/) {
        auto* request_body = soup_server_message_get_request_body(message);
        const char* seen = soup_message_headers_get_one(
            soup_server_message_get_request_headers(message), "X-Seen");
        const std::string reply =
            std::string(soup_server_message_get_method(message)) + " " +
            std::string(request_body->data, static_cast<size_t>(request_body->length)) + " " +
            (seen != nullptr ? seen : "");
        soup_server_message_set_response(message, "text/plain", SOUP_MEMORY_COPY, reply.data(),
                                         reply.size());
        soup_server_message_set_status(message, 200, nullptr);
    }
    static void limited(SoupServer* /*unused*/, SoupServerMessage* message, const char* /*unused*/,
                        GHashTable* /*unused*/, gpointer /*unused*/) {
        soup_message_headers_append(soup_server_message_get_response_headers(message),
                                    "Retry-After", "7");
        soup_server_message_set_status(message, 503, nullptr);
    }
    // Echoes each message; `bye` closes normally.
    static void socket(SoupServer* /*unused*/, SoupServerMessage* /*unused*/,
                       const char* /*unused*/, SoupWebsocketConnection* connection, gpointer self) {
        static_cast<LocalServer*>(self)->peers_.push_back(
            SOUP_WEBSOCKET_CONNECTION(g_object_ref(connection)));
        g_signal_connect(
            connection, "message",
            G_CALLBACK(+[](SoupWebsocketConnection* peer, gint, GBytes* bytes, gpointer) {
                gsize size = 0;
                const auto* data = static_cast<const char*>(g_bytes_get_data(bytes, &size));
                const std::string text(data, size);
                if (text == "bye") {
                    soup_websocket_connection_close(peer, 1000, nullptr);
                } else {
                    soup_websocket_connection_send_message(peer, SOUP_WEBSOCKET_DATA_TEXT, bytes);
                }
            }),
            nullptr);
        g_signal_connect(
            connection, "closed", G_CALLBACK(+[](SoupWebsocketConnection* peer, gpointer server) {
                // Releases the reference taken above, once.
                auto& peers = static_cast<LocalServer*>(server)->peers_;
                if (const auto found = std::ranges::find(peers, peer); found != peers.end()) {
                    peers.erase(found);
                    g_object_unref(peer);
                }
            }),
            self);
    }

    static void stall(SoupServer* /*unused*/, SoupServerMessage* message, const char* /*unused*/,
                      GHashTable* /*unused*/, gpointer /*unused*/) {
        soup_server_message_pause(message); // never answered
    }

    SoupServer* server_;
    guint port_ = 0;
    std::vector<SoupWebsocketConnection*> peers_; // each holds a reference, until it closes
};

struct Sent {
    std::optional<core::HttpResponse> response;
    std::optional<Error> error;
};

Sent send(const TestContext& loop, core::HttpClient& client, core::HttpRequest request) {
    Sent sent;
    bool done = false;
    TaskScope scope;
    scope.spawn(
        [](core::HttpClient& http, core::HttpRequest asked, Sent& out) -> Task<void> {
            out.response = co_await http.send(std::move(asked), {});
        }(client, std::move(request), sent),
        [&sent](const Error& error) { sent.error = error; });
    // Over when the scope has nothing left.
    (void)loop.pump([&scope, &done] {
        done = scope.active_count() == 0;
        return done;
    });
    return sent;
}

} // namespace

TEST_CASE("an http client sends a request and answers any status", "[platform][http]") {
    TestContext loop;
    GlibScheduler sched(loop.get());
    platform::SoupHttpClient client(sched, "lunebar-test", std::nullopt);
    LocalServer server;

    const auto echoed = send(loop, client,
                             {.method = "POST",
                              .url = server.url("/echo"),
                              .headers = {{"X-Seen", "yes"}, {"Content-Type", "text/plain"}},
                              .body = "payload",
                              .timeout = 2s});
    REQUIRE(echoed.response);
    CHECK(echoed.response->status == 200);
    CHECK(echoed.response->body == "POST payload yes");
    CHECK(core::find_header(echoed.response->headers, "content-type"));

    const auto missing = send(
        loop, client,
        {.method = "GET", .url = server.url("/nope"), .headers = {}, .body = {}, .timeout = 2s});
    REQUIRE(missing.response);
    CHECK(missing.response->status == 404);
    CHECK_FALSE(missing.response->reason.empty());

    const auto limited = send(
        loop, client,
        {.method = "GET", .url = server.url("/limited"), .headers = {}, .body = {}, .timeout = 2s});
    REQUIRE(limited.response);
    CHECK(core::find_header(limited.response->headers, "retry-after") == "7");
}

TEST_CASE("an http client says why a request could not be made", "[platform][http]") {
    TestContext loop;
    GlibScheduler sched(loop.get());
    platform::SoupHttpClient client(sched, "lunebar-test", std::nullopt);
    LocalServer server;
    const auto ask = [&](const std::string& method, const std::string& url,
                         std::chrono::milliseconds timeout, core::StringPairs headers = {}) {
        return send(loop, client,
                    {.method = method,
                     .url = url,
                     .headers = std::move(headers),
                     .body = {},
                     .timeout = timeout});
    };

    CHECK(ask("G ET", server.url("/echo"), 1s).error->kind() == ErrorKind::InvalidArgument);
    CHECK(ask("GET", server.url("/echo"), 1s, {{"bad name", "x"}}).error->kind() ==
          ErrorKind::InvalidArgument);
    CHECK(ask("GET", server.url("/echo"), 1s, {{"X-A", "a\r\nb"}}).error->kind() ==
          ErrorKind::InvalidArgument);
    CHECK(std::string(ask("GET", "not a url", 1s).error->what()) == "not a URL: not a url");
    CHECK(std::string(ask("GET", server.url("/stall"), 100ms).error->what()) ==
          "timed out after 0.1 s");
    // The cancelled request's completion is still queued: run it before the context goes.
    loop.pump_for(100ms);
}

namespace {

struct Socket {
    std::optional<std::optional<std::string>> ready;
    std::vector<std::string> messages;
    std::optional<std::optional<std::string>> ended;

    core::WebSocketCallbacks callbacks() {
        return {.on_ready = [this](std::optional<std::string> error) { ready = std::move(error); },
                .on_message = [this](std::string text) { messages.push_back(std::move(text)); },
                .on_end = [this](std::optional<std::string> reason) { ended = std::move(reason); }};
    }
};

std::string ws_url(const LocalServer& server, const std::string& path) {
    auto url = server.url(path);
    return "ws" + url.substr(4);
}

} // namespace

TEST_CASE("a websocket connects, sends and receives text, and ends when the peer closes",
          "[platform][websocket]") {
    TestContext loop;
    GlibScheduler sched(loop.get());
    platform::SoupHttpClient http(sched, "lunebar-test", std::nullopt);
    platform::SoupWebSocketClient client(sched, http);
    LocalServer server;
    Socket socket;

    const auto connection = client.connect({.url = ws_url(server, "/ws"),
                                            .headers = {{"X-A", "1"}},
                                            .protocols = {},
                                            .max_message_bytes = 1024},
                                           socket.callbacks());
    REQUIRE(loop.pump([&socket] { return socket.ready.has_value(); }));
    CHECK_FALSE(socket.ready->has_value());
    connection->send("hello");
    REQUIRE(loop.pump([&socket] { return !socket.messages.empty(); }));
    CHECK(socket.messages == std::vector<std::string>{"hello"});
    connection->send("bye");
    REQUIRE(loop.pump([&socket] { return socket.ended.has_value(); }));
    CHECK_FALSE(socket.ended->has_value());
    CHECK_THROWS_AS(connection->send("late"), Error);
}

TEST_CASE("a websocket keeps a NUL in a message, and closes on one over its limit",
          "[platform][websocket]") {
    TestContext loop;
    GlibScheduler sched(loop.get());
    platform::SoupHttpClient http(sched, "lunebar-test", std::nullopt);
    platform::SoupWebSocketClient client(sched, http);
    LocalServer server;
    Socket socket;

    const auto connection = client.connect(
        {.url = ws_url(server, "/ws"), .headers = {}, .protocols = {}, .max_message_bytes = 1024},
        socket.callbacks());
    REQUIRE(loop.pump([&socket] { return socket.ready.has_value(); }));
    const std::string with_nul("a\0b", 3);
    connection->send(with_nul);
    REQUIRE(loop.pump([&socket] { return !socket.messages.empty(); }));
    CHECK(socket.messages == std::vector<std::string>{with_nul});

    // The server echoes it back, over the 1 KiB this side accepts.
    connection->send(std::string(2000, 'x'));
    REQUIRE(loop.pump([&socket] { return socket.ended.has_value(); }));
    CHECK(socket.ended->has_value());
    CHECK(socket.messages.size() == 1);
    // Let the server side see the close too, or its connection is still held at exit.
    loop.pump_for(100ms);
}

TEST_CASE("a websocket handler can free its own connection", "[platform][websocket]") {
    TestContext loop;
    GlibScheduler sched(loop.get());
    platform::SoupHttpClient http(sched, "lunebar-test", std::nullopt);
    platform::SoupWebSocketClient client(sched, http);
    LocalServer server;

    // What JS does when a message makes it close the socket: the connection, and with it the
    // callbacks being run, are freed from inside the callback.
    std::unique_ptr<core::WebSocketConnection> connection;
    std::optional<std::optional<std::string>> ready;
    int messages = 0;
    std::string padding(1000, 'x'); // the closure's own storage: a freed one would be visible
    connection = client.connect(
        {.url = ws_url(server, "/ws"), .headers = {}, .protocols = {}, .max_message_bytes = 1024},
        {.on_ready = [&ready](std::optional<std::string> error) { ready = std::move(error); },
         .on_message =
             [&connection, &messages, padding](const std::string&) {
                 connection.reset();
                 ++messages;
                 CHECK(padding.size() == 1000);
             },
         .on_end = [](const std::optional<std::string>&) {}});
    REQUIRE(loop.pump([&ready] { return ready.has_value(); }));
    connection->send("hello");
    REQUIRE(loop.pump([&messages] { return messages > 0; }));
    CHECK(connection == nullptr);
    loop.pump_for(100ms);
    CHECK(messages == 1);
}

TEST_CASE("a websocket that cannot connect says why, and a destroyed one reports nothing",
          "[platform][websocket]") {
    TestContext loop;
    GlibScheduler sched(loop.get());
    platform::SoupHttpClient http(sched, "lunebar-test", std::nullopt);
    platform::SoupWebSocketClient client(sched, http);
    LocalServer server;

    Socket refused;
    const auto plain = client.connect(
        {.url = ws_url(server, "/echo"), .headers = {}, .protocols = {}, .max_message_bytes = 1024},
        refused.callbacks());
    REQUIRE(loop.pump([&refused] { return refused.ready.has_value(); }));
    CHECK(refused.ready->has_value());
    CHECK_THROWS_AS(
        client.connect({.url = "not a url", .headers = {}, .protocols = {}, .max_message_bytes = 1},
                       Socket{}.callbacks()),
        Error);

    Socket gone;
    {
        const auto connection = client.connect({.url = ws_url(server, "/ws"),
                                                .headers = {},
                                                .protocols = {},
                                                .max_message_bytes = 1024},
                                               gone.callbacks());
        REQUIRE(loop.pump([&gone] { return gone.ready.has_value(); }));
        connection->send("one");
    }
    loop.pump_for(100ms);
    CHECK(gone.messages.empty());
    CHECK_FALSE(gone.ended);
}
