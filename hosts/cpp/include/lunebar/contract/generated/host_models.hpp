// Generated from contract/host.json by tools/schema/host.py. Do not edit by hand.
#pragma once

#include "lunebar/contract/convert.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace lunebar::contract::models {

using ::lunebar::contract::from_value;
using ::lunebar::contract::to_value;

inline constexpr std::string_view kContractVersion = "0.1.0";

inline constexpr std::array<std::string_view, 2> kEngineFunctions = {
    "set_dispatch",
    "gc",
};

inline constexpr std::array<std::string_view, 100> kAllHostFunctions = {
    "set_dispatch",
    "gc",
    "info",
    "exit",
    "free",
    "handle_counts",
    "track_module",
    "log",
    "print",
    "file_exists",
    "monotonic_us",
    "real_us",
    "format_time",
    "timeout",
    "idle",
    "resumes",
    "token",
    "spawn_detached",
    "write",
    "pick",
    "read_file",
    "secret",
    "http",
    "socket",
    "websocket",
    "watch_file",
    "spawn",
    "dbus_call",
    "dbus_set",
    "dbus_proxy",
    "dbus_watch_name",
    "dbus_objects",
    "service_state",
    "service_call",
    "service_acquire",
    "service_touch",
    "service_write",
    "service_configure",
    "caps",
    "service_call_async",
    "service_open",
    "widget",
    "set",
    "get",
    "classes",
    "place",
    "remove",
    "invoke",
    "emit",
    "inspect",
    "connect",
    "geometry",
    "show_icon",
    "glyph_covered",
    "app_launch",
    "app_lookup",
    "ipc_reply",
    "ipc_on",
    "ipc_command",
    "set_bars",
    "set_content",
    "set_styles",
    "config_loaded",
    "config_failed",
    "is_reload",
    "place_bars",
    "temp_dir",
    "write_file",
    "remove_file",
    "read_text",
    "ipc_names",
    "test_window",
    "load_styles",
    "minimum_width",
    "keyboard_mode",
    "fake_apps",
    "icon_shown",
    "picture_shown",
    "icon_theme_has",
    "server_send",
    "server_drop",
    "fake_service",
    "service_requests",
    "service_following",
    "http_server",
    "http_route",
    "http_hits",
    "ws_push",
    "ws_close",
    "dbus_own",
    "dbus_count",
    "dbus_server",
    "dbus_object",
    "dbus_reply",
    "dbus_property",
    "dbus_calls",
    "ipc_call",
    "ipc_run",
    "dbus_service",
    "serve",
};

struct Info {
    std::string version;
    std::string config_dir;
    std::string home_dir;
    std::string hostname;
    std::vector<std::pair<std::string, std::string>> env;
    std::optional<std::string> test_file;
    bool display{};

    [[nodiscard]] bool operator==(const Info&) const = default;
};

struct Geometry {
    double x{};
    double width{};
    double window_width{};
    double window_height{};
    std::optional<double> monitor_height;

    [[nodiscard]] bool operator==(const Geometry&) const = default;
};

struct Inspected {
    struct Cell {
        double column{};
        double row{};
        double width{};

        [[nodiscard]] bool operator==(const Cell&) const = default;
    };

    std::optional<std::uint32_t> id;
    std::string type;
    std::vector<std::string> classes;
    bool visible{};
    bool sensitive{};
    std::optional<std::string> text;
    bool ellipsized{};
    std::optional<std::string> tooltip;
    std::optional<double> xalign;
    std::optional<Inspected::Cell> cell;
    bool hexpand{};
    bool checked{};
    std::vector<Inspected> children;

    [[nodiscard]] bool operator==(const Inspected&) const = default;
};

struct ServiceState {
    ValueObject values;
    bool ready{};

    [[nodiscard]] bool operator==(const ServiceState&) const = default;
};

struct AppEntry {
    struct Action {
        std::string id;
        std::string name;

        [[nodiscard]] bool operator==(const Action&) const = default;
    };

    std::string id;
    std::string name;
    std::optional<std::string> icon;
    std::vector<AppEntry::Action> actions;

    [[nodiscard]] bool operator==(const AppEntry&) const = default;
};

struct HttpRequest {
    std::string method;
    std::string url;
    std::vector<std::pair<std::string, std::string>> headers;
    std::optional<std::string> body;
    double timeout{};
    std::optional<std::string> pick;

    [[nodiscard]] bool operator==(const HttpRequest&) const = default;
};

struct HttpAnswer {
    double status{};
    std::string reason;
    std::vector<std::pair<std::string, std::string>> headers;
    std::string text;
    Value picked;

    [[nodiscard]] bool operator==(const HttpAnswer&) const = default;
};

struct DBusService {
    std::string name;
    std::string path;
    std::string manager;

    [[nodiscard]] bool operator==(const DBusService&) const = default;
};

struct HttpHit {
    std::string method;
    std::string path;
    std::string query;
    std::vector<std::pair<std::string, std::string>> headers;
    std::string body;

    [[nodiscard]] bool operator==(const HttpHit&) const = default;
};

struct Failure {
    std::string name;
    std::string message;
    std::string reason;

    [[nodiscard]] bool operator==(const Failure&) const = default;
};

struct StreamEnd {
    std::optional<std::string> error;
    std::optional<double> status;
    std::string stderr;

    [[nodiscard]] bool operator==(const StreamEnd&) const = default;
};

struct Output {
    std::string connector;
    std::string make;
    std::string model;
    std::string description;

    [[nodiscard]] bool operator==(const Output&) const = default;
};

[[nodiscard]] inline Value to_value(const Info& v);
[[nodiscard]] inline Info from_value(const Value& v, std::type_identity<Info>, std::string_view ctx);
[[nodiscard]] inline Value to_value(const Geometry& v);
[[nodiscard]] inline Geometry from_value(const Value& v, std::type_identity<Geometry>, std::string_view ctx);
[[nodiscard]] inline Value to_value(const Inspected::Cell& v);
[[nodiscard]] inline Inspected::Cell from_value(const Value& v, std::type_identity<Inspected::Cell>, std::string_view ctx);
[[nodiscard]] inline Value to_value(const Inspected& v);
[[nodiscard]] inline Inspected from_value(const Value& v, std::type_identity<Inspected>, std::string_view ctx);
[[nodiscard]] inline Value to_value(const ServiceState& v);
[[nodiscard]] inline ServiceState from_value(const Value& v, std::type_identity<ServiceState>, std::string_view ctx);
[[nodiscard]] inline Value to_value(const AppEntry::Action& v);
[[nodiscard]] inline AppEntry::Action from_value(const Value& v, std::type_identity<AppEntry::Action>, std::string_view ctx);
[[nodiscard]] inline Value to_value(const AppEntry& v);
[[nodiscard]] inline AppEntry from_value(const Value& v, std::type_identity<AppEntry>, std::string_view ctx);
[[nodiscard]] inline Value to_value(const HttpRequest& v);
[[nodiscard]] inline HttpRequest from_value(const Value& v, std::type_identity<HttpRequest>, std::string_view ctx);
[[nodiscard]] inline Value to_value(const HttpAnswer& v);
[[nodiscard]] inline HttpAnswer from_value(const Value& v, std::type_identity<HttpAnswer>, std::string_view ctx);
[[nodiscard]] inline Value to_value(const DBusService& v);
[[nodiscard]] inline DBusService from_value(const Value& v, std::type_identity<DBusService>, std::string_view ctx);
[[nodiscard]] inline Value to_value(const HttpHit& v);
[[nodiscard]] inline HttpHit from_value(const Value& v, std::type_identity<HttpHit>, std::string_view ctx);
[[nodiscard]] inline Value to_value(const Failure& v);
[[nodiscard]] inline Failure from_value(const Value& v, std::type_identity<Failure>, std::string_view ctx);
[[nodiscard]] inline Value to_value(const StreamEnd& v);
[[nodiscard]] inline StreamEnd from_value(const Value& v, std::type_identity<StreamEnd>, std::string_view ctx);
[[nodiscard]] inline Value to_value(const Output& v);
[[nodiscard]] inline Output from_value(const Value& v, std::type_identity<Output>, std::string_view ctx);

[[nodiscard]] inline Value to_value(const Info& v) {
    return Value::object({
        {"version", to_value(v.version)},
        {"config_dir", to_value(v.config_dir)},
        {"home_dir", to_value(v.home_dir)},
        {"hostname", to_value(v.hostname)},
        {"env", to_value(v.env)},
        {"test_file", to_value(v.test_file)},
        {"display", to_value(v.display)},
    });
}

[[nodiscard]] inline Info from_value(const Value& v, std::type_identity<Info>, std::string_view ctx) {
    if (v.as_object() == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an object, got {}", ctx, v.kind());
    }
    return Info{
        .version = from_value_as<std::string>(v.get("version"), "Info.version"),
        .config_dir = from_value_as<std::string>(v.get("config_dir"), "Info.config_dir"),
        .home_dir = from_value_as<std::string>(v.get("home_dir"), "Info.home_dir"),
        .hostname = from_value_as<std::string>(v.get("hostname"), "Info.hostname"),
        .env = from_value_as<std::vector<std::pair<std::string, std::string>>>(v.get("env"), "Info.env"),
        .test_file = from_value_as<std::optional<std::string>>(v.get("test_file"), "Info.test_file"),
        .display = from_value_as<bool>(v.get("display"), "Info.display"),
    };
}

[[nodiscard]] inline Value to_value(const Geometry& v) {
    return Value::object({
        {"x", to_value(v.x)},
        {"width", to_value(v.width)},
        {"window_width", to_value(v.window_width)},
        {"window_height", to_value(v.window_height)},
        {"monitor_height", to_value(v.monitor_height)},
    });
}

[[nodiscard]] inline Geometry from_value(const Value& v, std::type_identity<Geometry>, std::string_view ctx) {
    if (v.as_object() == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an object, got {}", ctx, v.kind());
    }
    return Geometry{
        .x = from_value_as<double>(v.get("x"), "Geometry.x"),
        .width = from_value_as<double>(v.get("width"), "Geometry.width"),
        .window_width = from_value_as<double>(v.get("window_width"), "Geometry.window_width"),
        .window_height = from_value_as<double>(v.get("window_height"), "Geometry.window_height"),
        .monitor_height = from_value_as<std::optional<double>>(v.get("monitor_height"), "Geometry.monitor_height"),
    };
}

[[nodiscard]] inline Value to_value(const Inspected::Cell& v) {
    return Value::object({
        {"column", to_value(v.column)},
        {"row", to_value(v.row)},
        {"width", to_value(v.width)},
    });
}

[[nodiscard]] inline Inspected::Cell from_value(const Value& v, std::type_identity<Inspected::Cell>, std::string_view ctx) {
    if (v.as_object() == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an object, got {}", ctx, v.kind());
    }
    return Inspected::Cell{
        .column = from_value_as<double>(v.get("column"), "Inspected::Cell.column"),
        .row = from_value_as<double>(v.get("row"), "Inspected::Cell.row"),
        .width = from_value_as<double>(v.get("width"), "Inspected::Cell.width"),
    };
}

[[nodiscard]] inline Value to_value(const Inspected& v) {
    return Value::object({
        {"id", to_value(v.id)},
        {"type", to_value(v.type)},
        {"classes", to_value(v.classes)},
        {"visible", to_value(v.visible)},
        {"sensitive", to_value(v.sensitive)},
        {"text", to_value(v.text)},
        {"ellipsized", to_value(v.ellipsized)},
        {"tooltip", to_value(v.tooltip)},
        {"xalign", to_value(v.xalign)},
        {"cell", to_value(v.cell)},
        {"hexpand", to_value(v.hexpand)},
        {"checked", to_value(v.checked)},
        {"children", to_value(v.children)},
    });
}

[[nodiscard]] inline Inspected from_value(const Value& v, std::type_identity<Inspected>, std::string_view ctx) {
    if (v.as_object() == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an object, got {}", ctx, v.kind());
    }
    return Inspected{
        .id = from_value_as<std::optional<std::uint32_t>>(v.get("id"), "Inspected.id"),
        .type = from_value_as<std::string>(v.get("type"), "Inspected.type"),
        .classes = from_value_as<std::vector<std::string>>(v.get("classes"), "Inspected.classes"),
        .visible = from_value_as<bool>(v.get("visible"), "Inspected.visible"),
        .sensitive = from_value_as<bool>(v.get("sensitive"), "Inspected.sensitive"),
        .text = from_value_as<std::optional<std::string>>(v.get("text"), "Inspected.text"),
        .ellipsized = from_value_as<bool>(v.get("ellipsized"), "Inspected.ellipsized"),
        .tooltip = from_value_as<std::optional<std::string>>(v.get("tooltip"), "Inspected.tooltip"),
        .xalign = from_value_as<std::optional<double>>(v.get("xalign"), "Inspected.xalign"),
        .cell = from_value_as<std::optional<Inspected::Cell>>(v.get("cell"), "Inspected.cell"),
        .hexpand = from_value_as<bool>(v.get("hexpand"), "Inspected.hexpand"),
        .checked = from_value_as<bool>(v.get("checked"), "Inspected.checked"),
        .children = from_value_as<std::vector<Inspected>>(v.get("children"), "Inspected.children"),
    };
}

[[nodiscard]] inline Value to_value(const ServiceState& v) {
    return Value::object({
        {"values", to_value(v.values)},
        {"ready", to_value(v.ready)},
    });
}

[[nodiscard]] inline ServiceState from_value(const Value& v, std::type_identity<ServiceState>, std::string_view ctx) {
    if (v.as_object() == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an object, got {}", ctx, v.kind());
    }
    return ServiceState{
        .values = from_value_as<ValueObject>(v.get("values"), "ServiceState.values"),
        .ready = from_value_as<bool>(v.get("ready"), "ServiceState.ready"),
    };
}

[[nodiscard]] inline Value to_value(const AppEntry::Action& v) {
    return Value::object({
        {"id", to_value(v.id)},
        {"name", to_value(v.name)},
    });
}

[[nodiscard]] inline AppEntry::Action from_value(const Value& v, std::type_identity<AppEntry::Action>, std::string_view ctx) {
    if (v.as_object() == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an object, got {}", ctx, v.kind());
    }
    return AppEntry::Action{
        .id = from_value_as<std::string>(v.get("id"), "AppEntry::Action.id"),
        .name = from_value_as<std::string>(v.get("name"), "AppEntry::Action.name"),
    };
}

[[nodiscard]] inline Value to_value(const AppEntry& v) {
    return Value::object({
        {"id", to_value(v.id)},
        {"name", to_value(v.name)},
        {"icon", to_value(v.icon)},
        {"actions", to_value(v.actions)},
    });
}

[[nodiscard]] inline AppEntry from_value(const Value& v, std::type_identity<AppEntry>, std::string_view ctx) {
    if (v.as_object() == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an object, got {}", ctx, v.kind());
    }
    return AppEntry{
        .id = from_value_as<std::string>(v.get("id"), "AppEntry.id"),
        .name = from_value_as<std::string>(v.get("name"), "AppEntry.name"),
        .icon = from_value_as<std::optional<std::string>>(v.get("icon"), "AppEntry.icon"),
        .actions = from_value_as<std::vector<AppEntry::Action>>(v.get("actions"), "AppEntry.actions"),
    };
}

[[nodiscard]] inline Value to_value(const HttpRequest& v) {
    ValueObject out;
    out.reserve(6);
    out.emplace_back("method", to_value(v.method));
    out.emplace_back("url", to_value(v.url));
    out.emplace_back("headers", to_value(v.headers));
    if (v.body.has_value()) {
        out.emplace_back("body", to_value(*v.body));
    }
    out.emplace_back("timeout", to_value(v.timeout));
    if (v.pick.has_value()) {
        out.emplace_back("pick", to_value(*v.pick));
    }
    return Value::object(std::move(out));
}

[[nodiscard]] inline HttpRequest from_value(const Value& v, std::type_identity<HttpRequest>, std::string_view ctx) {
    if (v.as_object() == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an object, got {}", ctx, v.kind());
    }
    return HttpRequest{
        .method = from_value_as<std::string>(v.get("method"), "HttpRequest.method"),
        .url = from_value_as<std::string>(v.get("url"), "HttpRequest.url"),
        .headers = from_value_as<std::vector<std::pair<std::string, std::string>>>(v.get("headers"), "HttpRequest.headers"),
        .body = from_value_as<std::optional<std::string>>(v.get("body"), "HttpRequest.body"),
        .timeout = from_value_as<double>(v.get("timeout"), "HttpRequest.timeout"),
        .pick = from_value_as<std::optional<std::string>>(v.get("pick"), "HttpRequest.pick"),
    };
}

[[nodiscard]] inline Value to_value(const HttpAnswer& v) {
    return Value::object({
        {"status", to_value(v.status)},
        {"reason", to_value(v.reason)},
        {"headers", to_value(v.headers)},
        {"text", to_value(v.text)},
        {"picked", to_value(v.picked)},
    });
}

[[nodiscard]] inline HttpAnswer from_value(const Value& v, std::type_identity<HttpAnswer>, std::string_view ctx) {
    if (v.as_object() == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an object, got {}", ctx, v.kind());
    }
    return HttpAnswer{
        .status = from_value_as<double>(v.get("status"), "HttpAnswer.status"),
        .reason = from_value_as<std::string>(v.get("reason"), "HttpAnswer.reason"),
        .headers = from_value_as<std::vector<std::pair<std::string, std::string>>>(v.get("headers"), "HttpAnswer.headers"),
        .text = from_value_as<std::string>(v.get("text"), "HttpAnswer.text"),
        .picked = from_value_as<Value>(v.get("picked"), "HttpAnswer.picked"),
    };
}

[[nodiscard]] inline Value to_value(const DBusService& v) {
    return Value::object({
        {"name", to_value(v.name)},
        {"path", to_value(v.path)},
        {"manager", to_value(v.manager)},
    });
}

[[nodiscard]] inline DBusService from_value(const Value& v, std::type_identity<DBusService>, std::string_view ctx) {
    if (v.as_object() == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an object, got {}", ctx, v.kind());
    }
    return DBusService{
        .name = from_value_as<std::string>(v.get("name"), "DBusService.name"),
        .path = from_value_as<std::string>(v.get("path"), "DBusService.path"),
        .manager = from_value_as<std::string>(v.get("manager"), "DBusService.manager"),
    };
}

[[nodiscard]] inline Value to_value(const HttpHit& v) {
    return Value::object({
        {"method", to_value(v.method)},
        {"path", to_value(v.path)},
        {"query", to_value(v.query)},
        {"headers", to_value(v.headers)},
        {"body", to_value(v.body)},
    });
}

[[nodiscard]] inline HttpHit from_value(const Value& v, std::type_identity<HttpHit>, std::string_view ctx) {
    if (v.as_object() == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an object, got {}", ctx, v.kind());
    }
    return HttpHit{
        .method = from_value_as<std::string>(v.get("method"), "HttpHit.method"),
        .path = from_value_as<std::string>(v.get("path"), "HttpHit.path"),
        .query = from_value_as<std::string>(v.get("query"), "HttpHit.query"),
        .headers = from_value_as<std::vector<std::pair<std::string, std::string>>>(v.get("headers"), "HttpHit.headers"),
        .body = from_value_as<std::string>(v.get("body"), "HttpHit.body"),
    };
}

[[nodiscard]] inline Value to_value(const Failure& v) {
    return Value::object({
        {"name", to_value(v.name)},
        {"message", to_value(v.message)},
        {"reason", to_value(v.reason)},
    });
}

[[nodiscard]] inline Failure from_value(const Value& v, std::type_identity<Failure>, std::string_view ctx) {
    if (v.as_object() == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an object, got {}", ctx, v.kind());
    }
    return Failure{
        .name = from_value_as<std::string>(v.get("name"), "Failure.name"),
        .message = from_value_as<std::string>(v.get("message"), "Failure.message"),
        .reason = from_value_as<std::string>(v.get("reason"), "Failure.reason"),
    };
}

[[nodiscard]] inline Value to_value(const StreamEnd& v) {
    return Value::object({
        {"error", to_value(v.error)},
        {"status", to_value(v.status)},
        {"stderr", to_value(v.stderr)},
    });
}

[[nodiscard]] inline StreamEnd from_value(const Value& v, std::type_identity<StreamEnd>, std::string_view ctx) {
    if (v.as_object() == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an object, got {}", ctx, v.kind());
    }
    return StreamEnd{
        .error = from_value_as<std::optional<std::string>>(v.get("error"), "StreamEnd.error"),
        .status = from_value_as<std::optional<double>>(v.get("status"), "StreamEnd.status"),
        .stderr = from_value_as<std::string>(v.get("stderr"), "StreamEnd.stderr"),
    };
}

[[nodiscard]] inline Value to_value(const Output& v) {
    return Value::object({
        {"connector", to_value(v.connector)},
        {"make", to_value(v.make)},
        {"model", to_value(v.model)},
        {"description", to_value(v.description)},
    });
}

[[nodiscard]] inline Output from_value(const Value& v, std::type_identity<Output>, std::string_view ctx) {
    if (v.as_object() == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an object, got {}", ctx, v.kind());
    }
    return Output{
        .connector = from_value_as<std::string>(v.get("connector"), "Output.connector"),
        .make = from_value_as<std::string>(v.get("make"), "Output.make"),
        .model = from_value_as<std::string>(v.get("model"), "Output.model"),
        .description = from_value_as<std::string>(v.get("description"), "Output.description"),
    };
}

} // namespace lunebar::contract::models
