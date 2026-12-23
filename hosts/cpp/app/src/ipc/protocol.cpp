#include "lunebar/app/ipc/protocol.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>

namespace lunebar::app::ipc {

using contract::Value;
using contract::ValueArray;
using contract::ValueObject;

namespace {

constexpr std::array<std::string_view, 3> kRequestFields{"command", "args", "options"};

std::string line_of(const Json& json) {
    auto line = json.dump(-1, ' ', false, Json::error_handler_t::replace);
    line.push_back('\n');
    return line;
}

std::optional<std::string> field_error(const Json& json) {
    for (const auto& [key, ignored] : json.items()) {
        if (!std::ranges::contains(kRequestFields, key)) {
            return std::format("not a request: unknown field '{}'", key);
        }
    }
    if (!json.contains("command") || !json["command"].is_string()) {
        return "not a request: a command is a string";
    }
    if (json.contains("args") && !json["args"].is_array()) {
        return "not a request: args is a list";
    }
    if (json.contains("options") && !json["options"].is_object()) {
        return "not a request: options is an object";
    }
    return std::nullopt;
}

} // namespace

std::expected<Request, std::string> parse_request(std::string_view line) {
    const auto json = Json::parse(line, nullptr, false);
    if (!json.is_object()) {
        return std::unexpected("not a request: not a JSON object");
    }
    if (auto error = field_error(json)) {
        return std::unexpected(std::move(*error));
    }
    return Request{.command = json["command"].get<std::string>(),
                   .args = json.value("args", Json::array()),
                   .options = json.value("options", Json::object())};
}

std::string request_line(const Request& request) {
    return line_of(
        {{"command", request.command}, {"args", request.args}, {"options", request.options}});
}

std::string reply_line(const Reply& reply) {
    return line_of(reply ? Json{{"ok", true}, {"result", *reply}}
                         : Json{{"ok", false}, {"error", reply.error()}});
}

std::expected<Reply, std::string> parse_reply(std::string_view line) {
    const auto json = Json::parse(line, nullptr, false);
    if (!json.is_object() || !json.contains("ok") || !json["ok"].is_boolean()) {
        auto text = std::string(line);
        std::erase(text, '\n');
        return std::unexpected(std::format("the bar sent a malformed reply: {}", text));
    }
    if (json["ok"].get<bool>()) {
        return Reply(json.value("result", Json()));
    }
    return Reply(std::unexpected(json.value("error", std::string("failed"))));
}

Json to_json(const Value& value) {
    return std::visit(
        [](const auto& each) -> Json {
            using Type = std::decay_t<decltype(each)>;
            if constexpr (std::is_same_v<Type, std::monostate>) {
                return nullptr;
            } else if constexpr (std::is_same_v<Type, contract::JsonText>) {
                return Json::parse(each.text, nullptr, false);
            } else if constexpr (std::is_same_v<Type, ValueArray>) {
                auto items = Json::array();
                for (const auto& item : each) {
                    items.push_back(to_json(item));
                }
                return items;
            } else if constexpr (std::is_same_v<Type, ValueObject>) {
                auto fields = Json::object();
                for (const auto& [key, item] : each) {
                    fields[key] = to_json(item);
                }
                return fields;
            } else if constexpr (std::is_same_v<Type, double>) {
                return std::isfinite(each) ? Json(each) : Json(nullptr);
            } else {
                return each;
            }
        },
        value.data);
}

Value from_json(const Json& json) {
    switch (json.type()) {
    case Json::value_t::boolean:
        return {json.get<bool>()};
    case Json::value_t::number_integer:
    case Json::value_t::number_unsigned:
        return {json.get<std::int64_t>()};
    case Json::value_t::number_float:
        return {json.get<double>()};
    case Json::value_t::string:
        return {json.get<std::string>()};
    case Json::value_t::array: {
        ValueArray items;
        for (const auto& item : json) {
            items.push_back(from_json(item));
        }
        return Value::array(std::move(items));
    }
    case Json::value_t::object: {
        ValueObject fields;
        for (const auto& [key, item] : json.items()) {
            fields.emplace_back(key, from_json(item));
        }
        return Value::object(std::move(fields));
    }
    default:
        return {};
    }
}

} // namespace lunebar::app::ipc
