#include "io_handlers.hpp"

#include "lunebar/contract/host_error.hpp"
#include "lunebar/core/frame_id.hpp"
#include "lunebar/core/http.hpp"
#include "lunebar/core/lines.hpp"
#include "lunebar/core/text.hpp"
#include "lunebar/pick/pick.hpp"

#include "process_stream.hpp"
#include "resources.hpp"

#include <format>

namespace lunebar::bridge {

using contract::HostError;
using contract::Value;
using contract::bindings::EventEmitter;

namespace {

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
    return {bridge_.handles().insert(std::make_unique<TokenResource>())};
}

Value IoHandlers::spawn_detached(std::vector<std::string> argv) {
    bridge_.require_running("spawn_detached");
    if (argv.empty()) {
        throw HostError::invalid("an empty command");
    }
    bridge_.processes().spawn_detached(argv);
    return {};
}

std::unique_ptr<contract::Resource> IoHandlers::spawn(std::vector<std::string> argv,
                                                      core::StringMap env, bool input,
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
    } else if (auto* websocket = bridge_.handles().get_as<WebSocketResource>(stream)) {
        websocket->send(text);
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

core::Task<Value> IoHandlers::secret(std::string name, std::stop_token stop) {
    auto found = co_await core::lookup_secret(
        bridge_.keyring(), bridge_.secret_files(), bridge_.pool(), bridge_.scheduler(),
        bridge_.config_dir(), std::move(name), std::move(stop));
    co_return found ? Value(std::move(*found)) : Value();
}

namespace {

/// A request from JS, and the jq program for a successful body.
struct HttpAsk {
    core::HttpRequest request;
    std::optional<std::string> pick;
};

/// The longest timeout JS may ask for, in seconds: a day, far past any sensible request, and
/// well inside what a `std::chrono::milliseconds` holds.
constexpr double kLongestTimeoutSeconds = 24.0 * 3600.0;

std::optional<std::string> text_field(const Value& fields, std::string_view key) {
    const auto text = fields.get(key).as_str();
    return text ? std::optional<std::string>(*text) : std::nullopt;
}

core::StringMap header_pairs(const Value& headers) {
    const auto* object = headers.as_object();
    if (object == nullptr) {
        throw HostError::invalid("headers is an object");
    }
    core::StringMap pairs;
    for (const auto& [name, value] : *object) {
        const auto text = value.as_str();
        if (!text) {
            throw HostError::invalid(std::format("header {} is not a string", name));
        }
        pairs.emplace_back(name, std::string(*text));
    }
    return pairs;
}

HttpAsk http_ask(const Value& fields) {
    const auto seconds = fields.get("timeout").as_f64();
    if (!seconds || !(*seconds > 0.0) || *seconds > kLongestTimeoutSeconds) {
        throw HostError::invalid("no timeout");
    }
    HttpAsk ask;
    ask.request.method = text_field(fields, "method").value_or("");
    ask.request.url = text_field(fields, "url").value_or("");
    if (ask.request.method.empty() || ask.request.url.empty()) {
        throw HostError::invalid(ask.request.method.empty() ? "no method" : "no url");
    }
    ask.request.headers = header_pairs(fields.get("headers"));
    ask.request.body = text_field(fields, "body");
    ask.request.timeout = std::chrono::milliseconds(static_cast<std::int64_t>(*seconds * 1000.0));
    ask.pick = text_field(fields, "pick");
    return ask;
}

/// Header names are lower case; a repeated one is joined with `, `.
Value header_object(const core::StringMap& headers) {
    contract::ValueObject joined;
    for (const auto& [name, value] : headers) {
        const auto same =
            std::ranges::find(joined, name, &contract::ValueObject::value_type::first);
        if (same == joined.end()) {
            joined.emplace_back(name, Value(value));
        } else {
            same->second = Value(std::string(*same->second.as_str()) + ", " + value);
        }
    }
    return Value::object(std::move(joined));
}

} // namespace

core::Task<Value> IoHandlers::http(Value request, std::stop_token stop) {
    auto ask = http_ask(request);
    auto response = co_await bridge_.http().send(std::move(ask.request), stop);
    // Only a success is reduced; other statuses are left whole for the caller's error.
    const bool reduce = ask.pick && response.status >= 200 && response.status < 300;
    Value picked;
    std::string text;
    if (reduce) {
        auto reduced = co_await bridge_.pool().run(
            bridge_.scheduler(), std::move(stop),
            [program = std::move(*ask.pick), body = std::move(response.body)] {
                return lunebar::pick::apply(program, body);
            });
        picked = Value::json(reduced_text(std::move(reduced)));
    } else {
        text = core::to_valid_utf8(response.body);
    }
    co_return Value::object({
        {"status", Value(static_cast<std::int64_t>(response.status))},
        {"reason", Value(std::move(response.reason))},
        {"headers", header_object(response.headers)},
        {"text", Value(std::move(text))},
        {"picked", std::move(picked)},
    });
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
        {.on_ready = [flow](const std::optional<std::string>& error) { flow->ready(error); },
         .on_data = [flow](std::string_view chunk) { flow->data(chunk); },
         .on_end = [flow](std::optional<std::string> error) { flow->end(std::move(error)); }});
    return std::make_unique<SocketResource>(std::move(connection), flow->freed);
}

namespace {

/// What a WebSocket's reports become on their way to JS. Shared by the three callbacks.
struct WebSocketFlow {
    EventEmitter events;
    std::string request_id;

    void ready(const std::optional<std::string>& error) {
        if (error) {
            events.emit("err", contract::error_to_value(HostError::failed(*error)));
        } else {
            events.emit("ready", Value());
        }
    }

    // `{ text, id }`, `id` null when there is none.
    void message(std::string text) {
        Value id;
        if (const auto found = core::find_frame_id(text, request_id)) {
            id = std::holds_alternative<double>(*found) ? Value(std::get<double>(*found))
                                                        : Value(std::get<std::string>(*found));
        }
        events.emit("message",
                    Value::object({{"text", Value(std::move(text))}, {"id", std::move(id)}}));
    }

    void end(std::optional<std::string> reason) {
        events.emit("ended",
                    Value::object({{"error", reason ? Value(std::move(*reason)) : Value()}}));
    }
};

} // namespace

std::unique_ptr<contract::Resource> IoHandlers::websocket(std::string url, core::StringMap headers,
                                                          std::vector<std::string> protocols,
                                                          std::uint32_t max_message_bytes,
                                                          std::string request_id,
                                                          EventEmitter events) {
    auto flow = std::make_shared<WebSocketFlow>(
        WebSocketFlow{.events = std::move(events), .request_id = std::move(request_id)});
    auto connection = bridge_.websockets().connect(
        {.url = std::move(url),
         .headers = std::move(headers),
         .protocols = std::move(protocols),
         .max_message_bytes = max_message_bytes},
        {.on_ready = [flow](const std::optional<std::string>& error) { flow->ready(error); },
         .on_message = [flow](std::string text) { flow->message(std::move(text)); },
         .on_end = [flow](std::optional<std::string> reason) { flow->end(std::move(reason)); }});
    return std::make_unique<WebSocketResource>(std::move(connection));
}

std::unique_ptr<contract::Resource> IoHandlers::watch_file(std::string path, EventEmitter events) {
    // The watcher calls back until the handle is freed, so the emitter can be shared.
    auto watch = bridge_.watcher().watch(std::move(path), [events = std::move(events)]() mutable {
        events.emit("changed", Value());
    });
    return std::make_unique<WatchResource>(std::move(watch));
}

} // namespace lunebar::bridge
