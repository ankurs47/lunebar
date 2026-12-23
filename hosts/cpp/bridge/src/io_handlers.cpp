#include "io_handlers.hpp"

#include "lunebar/contract/host_error.hpp"
#include "lunebar/core/lines.hpp"
#include "lunebar/pick/pick.hpp"

#include "process_stream.hpp"
#include "resources.hpp"

#include <format>

namespace lunebar::bridge {

using contract::HostError;
using contract::Value;
using contract::bindings::EventEmitter;

namespace {

[[noreturn]] void not_built(std::string_view what) {
    throw HostError::failed(std::format("{} is not built yet", what));
}

/// What a reduction made, or why it could not.
using Reduced = std::expected<std::string, lunebar::pick::Failure>;

std::string reduced_text(Reduced reduced) {
    if (!reduced) {
        throw HostError::pick(reduced.error().message);
    }
    return std::move(*reduced);
}

} // namespace

Value IoHandlers::token() {
    bridge_.require_running("token");
    return Value(bridge_.handles().insert(std::make_unique<TokenResource>()));
}

Value IoHandlers::spawn_detached(std::vector<std::string> argv) {
    bridge_.require_running("spawn_detached");
    if (argv.empty()) {
        throw HostError::invalid("an empty command");
    }
    bridge_.processes().spawn_detached(argv);
    return {};
}

std::unique_ptr<contract::Resource>
IoHandlers::spawn(std::vector<std::string> argv,
                  std::vector<std::pair<std::string, std::string>> env, bool input,
                  EventEmitter events) {
    // GLib asserts on an empty argv.
    if (argv.empty()) {
        throw HostError::invalid("argv is empty");
    }
    return ProcessStream::start(bridge_.processes(), std::move(argv), std::move(env), input,
                                std::move(events));
}

Value IoHandlers::write(std::uint32_t stream, std::string text) {
    if (auto* process = bridge_.handles().get_as<ProcessStream>(stream)) {
        process->write(text);
    } else if (auto* socket = bridge_.handles().get_as<SocketResource>(stream)) {
        socket->write(text);
    } else {
        throw HostError::failed("the stream is closed");
    }
    return {};
}

core::Task<Value> IoHandlers::read_file(std::string path, std::optional<std::string> program,
                                        std::stop_token stop) {
    // The file's text (reduced by `program` when given), or null when it does not exist. A failed
    // reduction is a value so it crosses the pool as a `PickError`, not a generic failure.
    auto read = co_await bridge_.pool().run(
        bridge_.scheduler(), std::move(stop),
        [path = std::move(path), program = std::move(program)]() -> std::optional<Reduced> {
            auto text = core::read_text_file(path);
            if (!text) {
                return std::nullopt;
            }
            return program ? lunebar::pick::apply(*program, *text) : Reduced(std::move(*text));
        });
    if (!read) {
        co_return Value();
    }
    co_return Value(reduced_text(std::move(*read)));
}

core::Task<Value> IoHandlers::pick(std::string program, std::string json, std::stop_token stop) {
    auto reduced =
        co_await bridge_.pool().run(bridge_.scheduler(), std::move(stop),
                                    [program = std::move(program), json = std::move(json)] {
                                        return lunebar::pick::apply(program, json);
                                    });
    co_return Value::json(reduced_text(std::move(reduced)));
}

core::Task<Value> IoHandlers::secret(std::string, std::stop_token) {
    not_built("secret");
}

core::Task<Value> IoHandlers::http(Value, std::stop_token) {
    not_built("http");
}

namespace {

/// What a socket's reports become on their way to JS. Shared by the three callbacks.
struct SocketFlow {
    EventEmitter events;
    core::LineSplitter lines;
    /// Set when JS frees the socket, possibly from inside an event this emits.
    std::shared_ptr<bool> freed = std::make_shared<bool>(false);

    void ready(const std::optional<std::string>& error) {
        if (error) {
            events.emit("err", contract::error_to_value(HostError::failed(*error)));
        } else {
            events.emit("ready", Value());
        }
    }

    void data(std::string_view chunk) {
        if (auto batch = lines.push(chunk)) {
            events.emit("lines", Value(std::move(*batch)));
        }
    }

    // Every line arrives before the end, unless JS frees the socket while it reads one.
    void end(std::optional<std::string> error) {
        if (auto last = lines.finish()) {
            events.emit("lines", Value(std::move(*last)));
        }
        if (*freed) {
            return;
        }
        events.emit("ended", Value::object({
                                 {"error", error ? Value(std::move(*error)) : Value()},
                                 {"status", Value()},
                                 {"stderr", ""},
                             }));
    }
};

} // namespace

std::unique_ptr<contract::Resource> IoHandlers::socket(std::string path, EventEmitter events) {
    auto flow = std::make_shared<SocketFlow>(SocketFlow{.events = std::move(events), .lines = {}});
    auto connection = bridge_.sockets().connect(
        std::move(path),
        {.on_ready = [flow](std::optional<std::string> error) { flow->ready(error); },
         .on_data = [flow](std::string_view chunk) { flow->data(chunk); },
         .on_end = [flow](std::optional<std::string> error) { flow->end(std::move(error)); }});
    return std::make_unique<SocketResource>(std::move(connection), flow->freed);
}

std::unique_ptr<contract::Resource>
IoHandlers::websocket(std::string, std::vector<std::pair<std::string, std::string>>,
                      std::vector<std::string>, std::uint32_t, std::string, EventEmitter) {
    not_built("websocket");
}

std::unique_ptr<contract::Resource> IoHandlers::watch_file(std::string path, EventEmitter events) {
    // The watcher calls back until the handle is freed, so the emitter can be shared.
    auto watch = bridge_.watcher().watch(std::move(path), [events = std::move(events)]() mutable {
        events.emit("changed", Value());
    });
    return std::make_unique<WatchResource>(std::move(watch));
}

} // namespace lunebar::bridge
