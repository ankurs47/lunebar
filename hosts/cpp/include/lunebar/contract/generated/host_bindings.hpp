// Generated from contract/host.json by tools/schema/host.py. Do not edit by hand.
#pragma once

#include "lunebar/contract/engine.hpp"
#include "lunebar/contract/resource.hpp"
#include "lunebar/contract/value.hpp"
#include "lunebar/core/task.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lunebar::contract::bindings {

/// Stream callback emitter passed to subscription handlers.
struct EventEmitter {
    std::move_only_function<void(std::string_view, ::lunebar::contract::Value)> send;

    void emit(std::string_view kind, ::lunebar::contract::Value payload) {
        if (send) {
            send(kind, std::move(payload));
        }
    }
};

namespace app {

class Handlers {
public:
    virtual ~Handlers() = default;

    virtual ::lunebar::contract::Value set_bars(std::span<const ::lunebar::contract::Value> placements) = 0;
    virtual ::lunebar::contract::Value set_content(std::string key, std::uint32_t widget) = 0;
    virtual ::lunebar::contract::Value set_styles(const ::lunebar::contract::Value& options) = 0;
    virtual ::lunebar::contract::Value config_loaded(std::string name, const ::lunebar::contract::Value& options) = 0;
    virtual ::lunebar::contract::Value config_failed(std::string message) = 0;
    virtual ::lunebar::contract::Value is_reload() = 0;
    virtual std::unique_ptr<::lunebar::contract::Resource> place_bars(EventEmitter events) = 0;
};

template <typename Registrar>
void register_handlers(Registrar& reg, Handlers& handlers) {
    reg.register_function("set_bars", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("set_bars", raw_args);
        const auto placements = wire_args.list(0);
        return handlers.set_bars(placements);
    });
    reg.register_function("set_content", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("set_content", raw_args);
        auto key = wire_args.string(0);
        const auto widget = wire_args.u32(1);
        return handlers.set_content(std::move(key), widget);
    });
    reg.register_function("set_styles", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("set_styles", raw_args);
        const auto& options = wire_args.get(0);
        return handlers.set_styles(options);
    });
    reg.register_function("config_loaded", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("config_loaded", raw_args);
        auto name = wire_args.string(0);
        const auto& options = wire_args.get(1);
        return handlers.config_loaded(std::move(name), options);
    });
    reg.register_function("config_failed", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("config_failed", raw_args);
        auto message = wire_args.string(0);
        return handlers.config_failed(std::move(message));
    });
    reg.register_function("is_reload", [&handlers](std::span<const ::lunebar::contract::Value> /*raw_args*/) -> ::lunebar::contract::Value {
        return handlers.is_reload();
    });
    reg.register_subscription("place_bars", [&handlers](std::span<const ::lunebar::contract::Value> /*raw_args*/, EventEmitter events) -> std::unique_ptr<::lunebar::contract::Resource> {
        return handlers.place_bars(std::move(events));
    });
}

} // namespace app

namespace core {

class Handlers {
public:
    virtual ~Handlers() = default;

    virtual ::lunebar::contract::Value info() = 0;
    virtual ::lunebar::contract::Value exit(std::int64_t code) = 0;
    virtual ::lunebar::contract::Value free(std::uint32_t handle) = 0;
    virtual ::lunebar::contract::Value handle_counts() = 0;
    virtual ::lunebar::contract::Value track_module(std::string path) = 0;
    virtual ::lunebar::contract::Value log(std::string level, std::string source, std::optional<std::string> widget, std::optional<std::string> file, std::int64_t line, std::string message) = 0;
    virtual ::lunebar::contract::Value print(std::string text, std::optional<bool> stderr) = 0;
    virtual ::lunebar::contract::Value file_exists(std::string path) = 0;
    virtual ::lunebar::contract::Value monotonic_us() = 0;
    virtual ::lunebar::contract::Value real_us() = 0;
};

template <typename Registrar>
void register_handlers(Registrar& reg, Handlers& handlers) {
    reg.register_function("info", [&handlers](std::span<const ::lunebar::contract::Value> /*raw_args*/) -> ::lunebar::contract::Value {
        return handlers.info();
    });
    reg.register_function("exit", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("exit", raw_args);
        const auto code = wire_args.i64(0);
        return handlers.exit(code);
    });
    reg.register_function("free", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("free", raw_args);
        const auto handle = wire_args.u32(0);
        return handlers.free(handle);
    });
    reg.register_function("handle_counts", [&handlers](std::span<const ::lunebar::contract::Value> /*raw_args*/) -> ::lunebar::contract::Value {
        return handlers.handle_counts();
    });
    reg.register_function("track_module", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("track_module", raw_args);
        auto path = wire_args.string(0);
        return handlers.track_module(std::move(path));
    });
    reg.register_function("log", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("log", raw_args);
        auto level = wire_args.string(0);
        auto source = wire_args.string(1);
        auto widget = wire_args.opt_string(2);
        auto file = wire_args.opt_string(3);
        const auto line = wire_args.i64(4);
        auto message = wire_args.string(5);
        return handlers.log(std::move(level), std::move(source), std::move(widget), std::move(file), line, std::move(message));
    });
    reg.register_function("print", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("print", raw_args);
        auto text = wire_args.string(0);
        auto stderr = wire_args.opt_bool(1);
        return handlers.print(std::move(text), std::move(stderr));
    });
    reg.register_function("file_exists", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("file_exists", raw_args);
        auto path = wire_args.string(0);
        return handlers.file_exists(std::move(path));
    });
    reg.register_function("monotonic_us", [&handlers](std::span<const ::lunebar::contract::Value> /*raw_args*/) -> ::lunebar::contract::Value {
        return handlers.monotonic_us();
    });
    reg.register_function("real_us", [&handlers](std::span<const ::lunebar::contract::Value> /*raw_args*/) -> ::lunebar::contract::Value {
        return handlers.real_us();
    });
}

} // namespace core

namespace dbus {

class Handlers {
public:
    virtual ~Handlers() = default;

    virtual ::lunebar::core::Task<::lunebar::contract::Value> dbus_call(std::uint32_t proxy, std::string method, std::string args, std::stop_token stop) = 0;
    virtual ::lunebar::core::Task<::lunebar::contract::Value> dbus_set(std::uint32_t proxy, std::string property, std::string value, std::stop_token stop) = 0;
    virtual std::unique_ptr<::lunebar::contract::Resource> dbus_proxy(std::string bus, std::string name, std::string path, std::string iface, EventEmitter events) = 0;
    virtual std::unique_ptr<::lunebar::contract::Resource> dbus_watch_name(std::string bus, std::string name, EventEmitter events) = 0;
    virtual std::unique_ptr<::lunebar::contract::Resource> dbus_objects(std::string bus, std::string name, std::string path, std::optional<std::string> pick, EventEmitter events) = 0;
};

template <typename Registrar>
void register_handlers(Registrar& reg, Handlers& handlers) {
    reg.register_request("dbus_call", [&handlers](std::span<const ::lunebar::contract::Value> raw_args, std::stop_token stop) -> ::lunebar::core::Task<::lunebar::contract::Value> {
        const ::lunebar::contract::Args wire_args("dbus_call", raw_args);
        const auto proxy = wire_args.u32(0);
        auto method = wire_args.string(1);
        auto args = wire_args.string(2);
        return handlers.dbus_call(proxy, std::move(method), std::move(args), std::move(stop));
    });
    reg.register_request("dbus_set", [&handlers](std::span<const ::lunebar::contract::Value> raw_args, std::stop_token stop) -> ::lunebar::core::Task<::lunebar::contract::Value> {
        const ::lunebar::contract::Args wire_args("dbus_set", raw_args);
        const auto proxy = wire_args.u32(0);
        auto property = wire_args.string(1);
        auto value = wire_args.string(2);
        return handlers.dbus_set(proxy, std::move(property), std::move(value), std::move(stop));
    });
    reg.register_subscription("dbus_proxy", [&handlers](std::span<const ::lunebar::contract::Value> raw_args, EventEmitter events) -> std::unique_ptr<::lunebar::contract::Resource> {
        const ::lunebar::contract::Args wire_args("dbus_proxy", raw_args);
        auto bus = wire_args.string(0);
        auto name = wire_args.string(1);
        auto path = wire_args.string(2);
        auto iface = wire_args.string(3);
        return handlers.dbus_proxy(std::move(bus), std::move(name), std::move(path), std::move(iface), std::move(events));
    });
    reg.register_subscription("dbus_watch_name", [&handlers](std::span<const ::lunebar::contract::Value> raw_args, EventEmitter events) -> std::unique_ptr<::lunebar::contract::Resource> {
        const ::lunebar::contract::Args wire_args("dbus_watch_name", raw_args);
        auto bus = wire_args.string(0);
        auto name = wire_args.string(1);
        return handlers.dbus_watch_name(std::move(bus), std::move(name), std::move(events));
    });
    reg.register_subscription("dbus_objects", [&handlers](std::span<const ::lunebar::contract::Value> raw_args, EventEmitter events) -> std::unique_ptr<::lunebar::contract::Resource> {
        const ::lunebar::contract::Args wire_args("dbus_objects", raw_args);
        auto bus = wire_args.string(0);
        auto name = wire_args.string(1);
        auto path = wire_args.string(2);
        auto pick = wire_args.opt_string(3);
        return handlers.dbus_objects(std::move(bus), std::move(name), std::move(path), std::move(pick), std::move(events));
    });
}

} // namespace dbus

namespace geometry {

class Handlers {
public:
    virtual ~Handlers() = default;

    virtual ::lunebar::contract::Value geometry(std::uint32_t widget) = 0;
};

template <typename Registrar>
void register_handlers(Registrar& reg, Handlers& handlers) {
    reg.register_function("geometry", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("geometry", raw_args);
        const auto widget = wire_args.u32(0);
        return handlers.geometry(widget);
    });
}

} // namespace geometry

namespace icons {

class Handlers {
public:
    virtual ~Handlers() = default;

    virtual ::lunebar::contract::Value show_icon(std::uint32_t image, std::string kind, const ::lunebar::contract::Value& value) = 0;
    virtual ::lunebar::contract::Value glyph_covered(std::uint32_t codepoint) = 0;
    virtual ::lunebar::contract::Value app_launch(std::string id, std::optional<std::string> action) = 0;
    virtual ::lunebar::core::Task<::lunebar::contract::Value> app_lookup(std::string app_id, std::stop_token stop) = 0;
};

template <typename Registrar>
void register_handlers(Registrar& reg, Handlers& handlers) {
    reg.register_function("show_icon", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("show_icon", raw_args);
        const auto image = wire_args.u32(0);
        auto kind = wire_args.string(1);
        const auto& value = wire_args.get(2);
        return handlers.show_icon(image, std::move(kind), value);
    });
    reg.register_function("glyph_covered", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("glyph_covered", raw_args);
        const auto codepoint = wire_args.u32(0);
        return handlers.glyph_covered(codepoint);
    });
    reg.register_function("app_launch", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("app_launch", raw_args);
        auto id = wire_args.string(0);
        auto action = wire_args.opt_string(1);
        return handlers.app_launch(std::move(id), std::move(action));
    });
    reg.register_request("app_lookup", [&handlers](std::span<const ::lunebar::contract::Value> raw_args, std::stop_token stop) -> ::lunebar::core::Task<::lunebar::contract::Value> {
        const ::lunebar::contract::Args wire_args("app_lookup", raw_args);
        auto app_id = wire_args.string(0);
        return handlers.app_lookup(std::move(app_id), std::move(stop));
    });
}

} // namespace icons

namespace io {

class Handlers {
public:
    virtual ~Handlers() = default;

    virtual ::lunebar::contract::Value token() = 0;
    virtual ::lunebar::contract::Value spawn_detached(std::vector<std::string> argv) = 0;
    virtual ::lunebar::contract::Value write(std::uint32_t stream, std::string text) = 0;
    virtual ::lunebar::core::Task<::lunebar::contract::Value> pick(std::string program, std::string json, std::stop_token stop) = 0;
    virtual ::lunebar::core::Task<::lunebar::contract::Value> read_file(std::string path, std::optional<std::string> pick, std::stop_token stop) = 0;
    virtual ::lunebar::core::Task<::lunebar::contract::Value> secret(std::string name, std::stop_token stop) = 0;
    virtual ::lunebar::core::Task<::lunebar::contract::Value> http(::lunebar::contract::Value request, std::stop_token stop) = 0;
    virtual std::unique_ptr<::lunebar::contract::Resource> socket(std::string path, EventEmitter events) = 0;
    virtual std::unique_ptr<::lunebar::contract::Resource> websocket(std::string url, std::vector<std::pair<std::string, std::string>> headers, std::vector<std::string> protocols, std::uint32_t max_message_bytes, std::string request_id, EventEmitter events) = 0;
    virtual std::unique_ptr<::lunebar::contract::Resource> watch_file(std::string path, EventEmitter events) = 0;
    virtual std::unique_ptr<::lunebar::contract::Resource> spawn(std::vector<std::string> argv, std::vector<std::pair<std::string, std::string>> env, bool input, EventEmitter events) = 0;
};

template <typename Registrar>
void register_handlers(Registrar& reg, Handlers& handlers) {
    reg.register_function("token", [&handlers](std::span<const ::lunebar::contract::Value> /*raw_args*/) -> ::lunebar::contract::Value {
        return handlers.token();
    });
    reg.register_function("spawn_detached", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("spawn_detached", raw_args);
        auto argv = wire_args.strings(0);
        return handlers.spawn_detached(std::move(argv));
    });
    reg.register_function("write", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("write", raw_args);
        const auto stream = wire_args.u32(0);
        auto text = wire_args.string(1);
        return handlers.write(stream, std::move(text));
    });
    reg.register_request("pick", [&handlers](std::span<const ::lunebar::contract::Value> raw_args, std::stop_token stop) -> ::lunebar::core::Task<::lunebar::contract::Value> {
        const ::lunebar::contract::Args wire_args("pick", raw_args);
        auto program = wire_args.string(0);
        auto json = wire_args.string(1);
        return handlers.pick(std::move(program), std::move(json), std::move(stop));
    });
    reg.register_request("read_file", [&handlers](std::span<const ::lunebar::contract::Value> raw_args, std::stop_token stop) -> ::lunebar::core::Task<::lunebar::contract::Value> {
        const ::lunebar::contract::Args wire_args("read_file", raw_args);
        auto path = wire_args.string(0);
        auto pick = wire_args.opt_string(1);
        return handlers.read_file(std::move(path), std::move(pick), std::move(stop));
    });
    reg.register_request("secret", [&handlers](std::span<const ::lunebar::contract::Value> raw_args, std::stop_token stop) -> ::lunebar::core::Task<::lunebar::contract::Value> {
        const ::lunebar::contract::Args wire_args("secret", raw_args);
        auto name = wire_args.string(0);
        return handlers.secret(std::move(name), std::move(stop));
    });
    reg.register_request("http", [&handlers](std::span<const ::lunebar::contract::Value> raw_args, std::stop_token stop) -> ::lunebar::core::Task<::lunebar::contract::Value> {
        const ::lunebar::contract::Args wire_args("http", raw_args);
        auto request = wire_args.get(0);
        return handlers.http(std::move(request), std::move(stop));
    });
    reg.register_subscription("socket", [&handlers](std::span<const ::lunebar::contract::Value> raw_args, EventEmitter events) -> std::unique_ptr<::lunebar::contract::Resource> {
        const ::lunebar::contract::Args wire_args("socket", raw_args);
        auto path = wire_args.string(0);
        return handlers.socket(std::move(path), std::move(events));
    });
    reg.register_subscription("websocket", [&handlers](std::span<const ::lunebar::contract::Value> raw_args, EventEmitter events) -> std::unique_ptr<::lunebar::contract::Resource> {
        const ::lunebar::contract::Args wire_args("websocket", raw_args);
        auto url = wire_args.string(0);
        auto headers = wire_args.string_map(1);
        auto protocols = wire_args.strings(2);
        const auto max_message_bytes = wire_args.u32(3);
        auto request_id = wire_args.string(4);
        return handlers.websocket(std::move(url), std::move(headers), std::move(protocols), max_message_bytes, std::move(request_id), std::move(events));
    });
    reg.register_subscription("watch_file", [&handlers](std::span<const ::lunebar::contract::Value> raw_args, EventEmitter events) -> std::unique_ptr<::lunebar::contract::Resource> {
        const ::lunebar::contract::Args wire_args("watch_file", raw_args);
        auto path = wire_args.string(0);
        return handlers.watch_file(std::move(path), std::move(events));
    });
    reg.register_subscription("spawn", [&handlers](std::span<const ::lunebar::contract::Value> raw_args, EventEmitter events) -> std::unique_ptr<::lunebar::contract::Resource> {
        const ::lunebar::contract::Args wire_args("spawn", raw_args);
        auto argv = wire_args.strings(0);
        auto env = wire_args.string_map(1);
        const auto input = wire_args.bool_val(2);
        return handlers.spawn(std::move(argv), std::move(env), input, std::move(events));
    });
}

} // namespace io

namespace ipc {

class Handlers {
public:
    virtual ~Handlers() = default;

    virtual ::lunebar::contract::Value ipc_reply(std::uint32_t request, bool ok, const ::lunebar::contract::Value& value) = 0;
    virtual std::unique_ptr<::lunebar::contract::Resource> ipc_on(std::string name, EventEmitter events) = 0;
    virtual std::unique_ptr<::lunebar::contract::Resource> ipc_command(std::string command, EventEmitter events) = 0;
};

template <typename Registrar>
void register_handlers(Registrar& reg, Handlers& handlers) {
    reg.register_function("ipc_reply", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("ipc_reply", raw_args);
        const auto request = wire_args.u32(0);
        const auto ok = wire_args.bool_val(1);
        const auto& value = wire_args.get(2);
        return handlers.ipc_reply(request, ok, value);
    });
    reg.register_subscription("ipc_on", [&handlers](std::span<const ::lunebar::contract::Value> raw_args, EventEmitter events) -> std::unique_ptr<::lunebar::contract::Resource> {
        const ::lunebar::contract::Args wire_args("ipc_on", raw_args);
        auto name = wire_args.string(0);
        return handlers.ipc_on(std::move(name), std::move(events));
    });
    reg.register_subscription("ipc_command", [&handlers](std::span<const ::lunebar::contract::Value> raw_args, EventEmitter events) -> std::unique_ptr<::lunebar::contract::Resource> {
        const ::lunebar::contract::Args wire_args("ipc_command", raw_args);
        auto command = wire_args.string(0);
        return handlers.ipc_command(std::move(command), std::move(events));
    });
}

} // namespace ipc

namespace services {

class Handlers {
public:
    virtual ~Handlers() = default;

    virtual ::lunebar::contract::Value service_state(std::string name) = 0;
    virtual ::lunebar::contract::Value service_call(std::string name, std::string method, std::span<const ::lunebar::contract::Value> args) = 0;
    virtual ::lunebar::contract::Value service_acquire(std::string name, std::string feed) = 0;
    virtual ::lunebar::contract::Value service_touch(std::string name, std::string feed) = 0;
    virtual ::lunebar::contract::Value service_write(std::string name, std::optional<std::string> list, const ::lunebar::contract::Value& id, std::string field, const ::lunebar::contract::Value& value) = 0;
    virtual ::lunebar::contract::Value service_configure(std::optional<std::string> name, const ::lunebar::contract::Value& options) = 0;
    virtual ::lunebar::contract::Value caps() = 0;
    virtual ::lunebar::core::Task<::lunebar::contract::Value> service_call_async(std::string name, std::string method, ::lunebar::contract::ValueArray args, std::stop_token stop) = 0;
    virtual std::unique_ptr<::lunebar::contract::Resource> service_open(std::string name, EventEmitter events) = 0;
};

template <typename Registrar>
void register_handlers(Registrar& reg, Handlers& handlers) {
    reg.register_function("service_state", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("service_state", raw_args);
        auto name = wire_args.string(0);
        return handlers.service_state(std::move(name));
    });
    reg.register_function("service_call", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("service_call", raw_args);
        auto name = wire_args.string(0);
        auto method = wire_args.string(1);
        const auto args = wire_args.list(2);
        return handlers.service_call(std::move(name), std::move(method), args);
    });
    reg.register_function("service_acquire", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("service_acquire", raw_args);
        auto name = wire_args.string(0);
        auto feed = wire_args.string(1);
        return handlers.service_acquire(std::move(name), std::move(feed));
    });
    reg.register_function("service_touch", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("service_touch", raw_args);
        auto name = wire_args.string(0);
        auto feed = wire_args.string(1);
        return handlers.service_touch(std::move(name), std::move(feed));
    });
    reg.register_function("service_write", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("service_write", raw_args);
        auto name = wire_args.string(0);
        auto list = wire_args.opt_string(1);
        const auto& id = wire_args.get(2);
        auto field = wire_args.string(3);
        const auto& value = wire_args.get(4);
        return handlers.service_write(std::move(name), std::move(list), id, std::move(field), value);
    });
    reg.register_function("service_configure", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("service_configure", raw_args);
        auto name = wire_args.opt_string(0);
        const auto& options = wire_args.get(1);
        return handlers.service_configure(std::move(name), options);
    });
    reg.register_function("caps", [&handlers](std::span<const ::lunebar::contract::Value> /*raw_args*/) -> ::lunebar::contract::Value {
        return handlers.caps();
    });
    reg.register_request("service_call_async", [&handlers](std::span<const ::lunebar::contract::Value> raw_args, std::stop_token stop) -> ::lunebar::core::Task<::lunebar::contract::Value> {
        const ::lunebar::contract::Args wire_args("service_call_async", raw_args);
        auto name = wire_args.string(0);
        auto method = wire_args.string(1);
        const auto args_view = wire_args.list(2);
        ::lunebar::contract::ValueArray args(args_view.begin(), args_view.end());
        return handlers.service_call_async(std::move(name), std::move(method), std::move(args), std::move(stop));
    });
    reg.register_subscription("service_open", [&handlers](std::span<const ::lunebar::contract::Value> raw_args, EventEmitter events) -> std::unique_ptr<::lunebar::contract::Resource> {
        const ::lunebar::contract::Args wire_args("service_open", raw_args);
        auto name = wire_args.string(0);
        return handlers.service_open(std::move(name), std::move(events));
    });
}

} // namespace services

namespace testing {

class Handlers {
public:
    virtual ~Handlers() = default;

    virtual ::lunebar::contract::Value temp_dir() = 0;
    virtual ::lunebar::contract::Value write_file(std::string path, std::string text) = 0;
    virtual ::lunebar::contract::Value remove_file(std::string path) = 0;
    virtual ::lunebar::contract::Value read_text(std::string path) = 0;
    virtual ::lunebar::contract::Value ipc_names() = 0;
    virtual ::lunebar::contract::Value test_window(std::uint32_t widget, std::optional<std::uint32_t> width, std::optional<std::uint32_t> height) = 0;
    virtual ::lunebar::contract::Value load_styles(std::string config_dir) = 0;
    virtual ::lunebar::contract::Value minimum_width(std::uint32_t widget) = 0;
    virtual ::lunebar::contract::Value keyboard_mode(std::uint32_t widget) = 0;
    virtual ::lunebar::contract::Value fake_apps(const ::lunebar::contract::Value& apps) = 0;
    virtual ::lunebar::contract::Value icon_shown(std::uint32_t image) = 0;
    virtual ::lunebar::contract::Value picture_shown(std::uint32_t picture) = 0;
    virtual ::lunebar::contract::Value icon_theme_has(std::string name) = 0;
    virtual ::lunebar::contract::Value server_send(std::uint32_t server, std::string text) = 0;
    virtual ::lunebar::contract::Value server_drop(std::uint32_t server) = 0;
    virtual ::lunebar::contract::Value fake_service(std::string name, const ::lunebar::contract::Value& snapshot, const ::lunebar::contract::Value& options) = 0;
    virtual ::lunebar::contract::Value service_requests(std::string name) = 0;
    virtual ::lunebar::contract::Value service_following(std::string name) = 0;
    virtual ::lunebar::contract::Value http_server() = 0;
    virtual ::lunebar::contract::Value http_route(std::string path, const ::lunebar::contract::Value& route) = 0;
    virtual ::lunebar::contract::Value http_hits() = 0;
    virtual ::lunebar::contract::Value ws_push(std::string text) = 0;
    virtual ::lunebar::contract::Value ws_close(std::uint32_t code) = 0;
    virtual ::lunebar::contract::Value dbus_own(bool owned) = 0;
    virtual ::lunebar::contract::Value dbus_count(std::uint32_t count) = 0;
    virtual ::lunebar::contract::Value dbus_server(std::string name) = 0;
    virtual ::lunebar::contract::Value dbus_object(std::string path, std::string xml) = 0;
    virtual ::lunebar::contract::Value dbus_reply(std::string path, std::string method, std::string text) = 0;
    virtual ::lunebar::contract::Value dbus_property(std::string path, std::string name, std::string text, bool invalidate) = 0;
    virtual ::lunebar::contract::Value dbus_calls(std::string path) = 0;
    virtual ::lunebar::core::Task<::lunebar::contract::Value> ipc_call(std::string name, ::lunebar::contract::ValueArray args, std::stop_token stop) = 0;
    virtual ::lunebar::core::Task<::lunebar::contract::Value> ipc_run(std::string command, ::lunebar::contract::ValueArray args, std::stop_token stop) = 0;
    virtual ::lunebar::core::Task<::lunebar::contract::Value> dbus_service(std::stop_token stop) = 0;
    virtual std::unique_ptr<::lunebar::contract::Resource> serve(std::string path, EventEmitter events) = 0;
};

template <typename Registrar>
void register_handlers(Registrar& reg, Handlers& handlers) {
    reg.register_function("temp_dir", [&handlers](std::span<const ::lunebar::contract::Value> /*raw_args*/) -> ::lunebar::contract::Value {
        return handlers.temp_dir();
    });
    reg.register_function("write_file", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("write_file", raw_args);
        auto path = wire_args.string(0);
        auto text = wire_args.string(1);
        return handlers.write_file(std::move(path), std::move(text));
    });
    reg.register_function("remove_file", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("remove_file", raw_args);
        auto path = wire_args.string(0);
        return handlers.remove_file(std::move(path));
    });
    reg.register_function("read_text", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("read_text", raw_args);
        auto path = wire_args.string(0);
        return handlers.read_text(std::move(path));
    });
    reg.register_function("ipc_names", [&handlers](std::span<const ::lunebar::contract::Value> /*raw_args*/) -> ::lunebar::contract::Value {
        return handlers.ipc_names();
    });
    reg.register_function("test_window", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("test_window", raw_args);
        const auto widget = wire_args.u32(0);
        auto width = wire_args.opt_u32(1);
        auto height = wire_args.opt_u32(2);
        return handlers.test_window(widget, std::move(width), std::move(height));
    });
    reg.register_function("load_styles", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("load_styles", raw_args);
        auto config_dir = wire_args.string(0);
        return handlers.load_styles(std::move(config_dir));
    });
    reg.register_function("minimum_width", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("minimum_width", raw_args);
        const auto widget = wire_args.u32(0);
        return handlers.minimum_width(widget);
    });
    reg.register_function("keyboard_mode", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("keyboard_mode", raw_args);
        const auto widget = wire_args.u32(0);
        return handlers.keyboard_mode(widget);
    });
    reg.register_function("fake_apps", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("fake_apps", raw_args);
        const auto& apps = wire_args.get(0);
        return handlers.fake_apps(apps);
    });
    reg.register_function("icon_shown", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("icon_shown", raw_args);
        const auto image = wire_args.u32(0);
        return handlers.icon_shown(image);
    });
    reg.register_function("picture_shown", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("picture_shown", raw_args);
        const auto picture = wire_args.u32(0);
        return handlers.picture_shown(picture);
    });
    reg.register_function("icon_theme_has", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("icon_theme_has", raw_args);
        auto name = wire_args.string(0);
        return handlers.icon_theme_has(std::move(name));
    });
    reg.register_function("server_send", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("server_send", raw_args);
        const auto server = wire_args.u32(0);
        auto text = wire_args.string(1);
        return handlers.server_send(server, std::move(text));
    });
    reg.register_function("server_drop", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("server_drop", raw_args);
        const auto server = wire_args.u32(0);
        return handlers.server_drop(server);
    });
    reg.register_function("fake_service", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("fake_service", raw_args);
        auto name = wire_args.string(0);
        const auto& snapshot = wire_args.get(1);
        const auto& options = wire_args.get(2);
        return handlers.fake_service(std::move(name), snapshot, options);
    });
    reg.register_function("service_requests", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("service_requests", raw_args);
        auto name = wire_args.string(0);
        return handlers.service_requests(std::move(name));
    });
    reg.register_function("service_following", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("service_following", raw_args);
        auto name = wire_args.string(0);
        return handlers.service_following(std::move(name));
    });
    reg.register_function("http_server", [&handlers](std::span<const ::lunebar::contract::Value> /*raw_args*/) -> ::lunebar::contract::Value {
        return handlers.http_server();
    });
    reg.register_function("http_route", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("http_route", raw_args);
        auto path = wire_args.string(0);
        const auto& route = wire_args.get(1);
        return handlers.http_route(std::move(path), route);
    });
    reg.register_function("http_hits", [&handlers](std::span<const ::lunebar::contract::Value> /*raw_args*/) -> ::lunebar::contract::Value {
        return handlers.http_hits();
    });
    reg.register_function("ws_push", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("ws_push", raw_args);
        auto text = wire_args.string(0);
        return handlers.ws_push(std::move(text));
    });
    reg.register_function("ws_close", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("ws_close", raw_args);
        const auto code = wire_args.u32(0);
        return handlers.ws_close(code);
    });
    reg.register_function("dbus_own", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("dbus_own", raw_args);
        const auto owned = wire_args.bool_val(0);
        return handlers.dbus_own(owned);
    });
    reg.register_function("dbus_count", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("dbus_count", raw_args);
        const auto count = wire_args.u32(0);
        return handlers.dbus_count(count);
    });
    reg.register_function("dbus_server", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("dbus_server", raw_args);
        auto name = wire_args.string(0);
        return handlers.dbus_server(std::move(name));
    });
    reg.register_function("dbus_object", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("dbus_object", raw_args);
        auto path = wire_args.string(0);
        auto xml = wire_args.string(1);
        return handlers.dbus_object(std::move(path), std::move(xml));
    });
    reg.register_function("dbus_reply", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("dbus_reply", raw_args);
        auto path = wire_args.string(0);
        auto method = wire_args.string(1);
        auto text = wire_args.string(2);
        return handlers.dbus_reply(std::move(path), std::move(method), std::move(text));
    });
    reg.register_function("dbus_property", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("dbus_property", raw_args);
        auto path = wire_args.string(0);
        auto name = wire_args.string(1);
        auto text = wire_args.string(2);
        const auto invalidate = wire_args.bool_val(3);
        return handlers.dbus_property(std::move(path), std::move(name), std::move(text), invalidate);
    });
    reg.register_function("dbus_calls", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("dbus_calls", raw_args);
        auto path = wire_args.string(0);
        return handlers.dbus_calls(std::move(path));
    });
    reg.register_request("ipc_call", [&handlers](std::span<const ::lunebar::contract::Value> raw_args, std::stop_token stop) -> ::lunebar::core::Task<::lunebar::contract::Value> {
        const ::lunebar::contract::Args wire_args("ipc_call", raw_args);
        auto name = wire_args.string(0);
        const auto args_view = wire_args.list(1);
        ::lunebar::contract::ValueArray args(args_view.begin(), args_view.end());
        return handlers.ipc_call(std::move(name), std::move(args), std::move(stop));
    });
    reg.register_request("ipc_run", [&handlers](std::span<const ::lunebar::contract::Value> raw_args, std::stop_token stop) -> ::lunebar::core::Task<::lunebar::contract::Value> {
        const ::lunebar::contract::Args wire_args("ipc_run", raw_args);
        auto command = wire_args.string(0);
        const auto args_view = wire_args.list(1);
        ::lunebar::contract::ValueArray args(args_view.begin(), args_view.end());
        return handlers.ipc_run(std::move(command), std::move(args), std::move(stop));
    });
    reg.register_request("dbus_service", [&handlers](std::span<const ::lunebar::contract::Value> /*raw_args*/, std::stop_token stop) -> ::lunebar::core::Task<::lunebar::contract::Value> {
        return handlers.dbus_service(std::move(stop));
    });
    reg.register_subscription("serve", [&handlers](std::span<const ::lunebar::contract::Value> raw_args, EventEmitter events) -> std::unique_ptr<::lunebar::contract::Resource> {
        const ::lunebar::contract::Args wire_args("serve", raw_args);
        auto path = wire_args.string(0);
        return handlers.serve(std::move(path), std::move(events));
    });
}

} // namespace testing

namespace time {

class Handlers {
public:
    virtual ~Handlers() = default;

    virtual ::lunebar::contract::Value format_time(std::string format, std::int64_t unix_us, std::optional<std::string> timezone) = 0;
    virtual std::unique_ptr<::lunebar::contract::Resource> timeout(std::int64_t ms, bool coarse, EventEmitter events) = 0;
    virtual std::unique_ptr<::lunebar::contract::Resource> idle(std::string priority, EventEmitter events) = 0;
    virtual std::unique_ptr<::lunebar::contract::Resource> resumes(EventEmitter events) = 0;
};

template <typename Registrar>
void register_handlers(Registrar& reg, Handlers& handlers) {
    reg.register_function("format_time", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("format_time", raw_args);
        auto format = wire_args.string(0);
        const auto unix_us = wire_args.i64(1);
        auto timezone = wire_args.opt_string(2);
        return handlers.format_time(std::move(format), unix_us, std::move(timezone));
    });
    reg.register_subscription("timeout", [&handlers](std::span<const ::lunebar::contract::Value> raw_args, EventEmitter events) -> std::unique_ptr<::lunebar::contract::Resource> {
        const ::lunebar::contract::Args wire_args("timeout", raw_args);
        const auto ms = wire_args.i64(0);
        const auto coarse = wire_args.bool_val(1);
        return handlers.timeout(ms, coarse, std::move(events));
    });
    reg.register_subscription("idle", [&handlers](std::span<const ::lunebar::contract::Value> raw_args, EventEmitter events) -> std::unique_ptr<::lunebar::contract::Resource> {
        const ::lunebar::contract::Args wire_args("idle", raw_args);
        auto priority = wire_args.string(0);
        return handlers.idle(std::move(priority), std::move(events));
    });
    reg.register_subscription("resumes", [&handlers](std::span<const ::lunebar::contract::Value> /*raw_args*/, EventEmitter events) -> std::unique_ptr<::lunebar::contract::Resource> {
        return handlers.resumes(std::move(events));
    });
}

} // namespace time

namespace widgets {

class Handlers {
public:
    virtual ~Handlers() = default;

    virtual ::lunebar::contract::Value widget(std::string type) = 0;
    virtual ::lunebar::contract::Value set(std::uint32_t widget, std::string property, const ::lunebar::contract::Value& value) = 0;
    virtual ::lunebar::contract::Value get(std::uint32_t widget, std::string property) = 0;
    virtual ::lunebar::contract::Value classes(std::uint32_t widget, std::vector<std::string> add, std::vector<std::string> remove) = 0;
    virtual ::lunebar::contract::Value place(std::uint32_t parent, std::uint32_t child, std::uint32_t after) = 0;
    virtual ::lunebar::contract::Value remove(std::uint32_t parent, std::uint32_t child) = 0;
    virtual ::lunebar::contract::Value invoke(std::uint32_t widget, std::string method, std::span<const ::lunebar::contract::Value> args) = 0;
    virtual ::lunebar::contract::Value emit(std::uint32_t widget, std::string event, const ::lunebar::contract::Value& value) = 0;
    virtual ::lunebar::contract::Value inspect(std::uint32_t widget) = 0;
    virtual std::unique_ptr<::lunebar::contract::Resource> connect(std::uint32_t widget, std::string event, EventEmitter events) = 0;
};

template <typename Registrar>
void register_handlers(Registrar& reg, Handlers& handlers) {
    reg.register_function("widget", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("widget", raw_args);
        auto type = wire_args.string(0);
        return handlers.widget(std::move(type));
    });
    reg.register_function("set", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("set", raw_args);
        const auto widget = wire_args.u32(0);
        auto property = wire_args.string(1);
        const auto& value = wire_args.get(2);
        return handlers.set(widget, std::move(property), value);
    });
    reg.register_function("get", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("get", raw_args);
        const auto widget = wire_args.u32(0);
        auto property = wire_args.string(1);
        return handlers.get(widget, std::move(property));
    });
    reg.register_function("classes", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("classes", raw_args);
        const auto widget = wire_args.u32(0);
        auto add = wire_args.strings(1);
        auto remove = wire_args.strings(2);
        return handlers.classes(widget, std::move(add), std::move(remove));
    });
    reg.register_function("place", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("place", raw_args);
        const auto parent = wire_args.u32(0);
        const auto child = wire_args.u32(1);
        const auto after = wire_args.u32(2);
        return handlers.place(parent, child, after);
    });
    reg.register_function("remove", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("remove", raw_args);
        const auto parent = wire_args.u32(0);
        const auto child = wire_args.u32(1);
        return handlers.remove(parent, child);
    });
    reg.register_function("invoke", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("invoke", raw_args);
        const auto widget = wire_args.u32(0);
        auto method = wire_args.string(1);
        const auto args = wire_args.rest(2);
        return handlers.invoke(widget, std::move(method), args);
    });
    reg.register_function("emit", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("emit", raw_args);
        const auto widget = wire_args.u32(0);
        auto event = wire_args.string(1);
        const auto& value = wire_args.get(2);
        return handlers.emit(widget, std::move(event), value);
    });
    reg.register_function("inspect", [&handlers](std::span<const ::lunebar::contract::Value> raw_args) -> ::lunebar::contract::Value {
        const ::lunebar::contract::Args wire_args("inspect", raw_args);
        const auto widget = wire_args.u32(0);
        return handlers.inspect(widget);
    });
    reg.register_subscription("connect", [&handlers](std::span<const ::lunebar::contract::Value> raw_args, EventEmitter events) -> std::unique_ptr<::lunebar::contract::Resource> {
        const ::lunebar::contract::Args wire_args("connect", raw_args);
        const auto widget = wire_args.u32(0);
        auto event = wire_args.string(1);
        return handlers.connect(widget, std::move(event), std::move(events));
    });
}

} // namespace widgets

} // namespace lunebar::contract::bindings
