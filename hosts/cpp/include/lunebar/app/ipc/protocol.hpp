#pragma once

// What the bar and `lunebar msg` say to each other over the socket: one JSON line each way.

#include "lunebar/contract/value.hpp"

#include <nlohmann/json.hpp>

#include <expected>
#include <string>
#include <string_view>

namespace lunebar::app::ipc {

using Json = nlohmann::ordered_json;

/// `{ "command": ..., "args": [...], "options": {...} }`; args and options may be left out.
struct Request {
    std::string command;
    Json args = Json::array();
    Json options = Json::object();

    [[nodiscard]] static Request of(std::string command, Json args = Json::array()) {
        return {.command = std::move(command), .args = std::move(args), .options = Json::object()};
    }
    [[nodiscard]] bool operator==(const Request&) const = default;
};

/// What a command answered: its result, or the error it failed with.
using Reply = std::expected<Json, std::string>;

/// The request on a line (a request is one line, newline included); the reason it is not one.
[[nodiscard]] std::expected<Request, std::string> parse_request(std::string_view line);
[[nodiscard]] std::string request_line(const Request& request);

[[nodiscard]] std::string reply_line(const Reply& reply);
/// The reply a line says; the reason it isn't one when the bar sent something else.
[[nodiscard]] std::expected<Reply, std::string> parse_reply(std::string_view line);

/// A host value as JSON and back: how a service's values reach the command line.
[[nodiscard]] Json to_json(const contract::Value& value);
[[nodiscard]] contract::Value from_json(const Json& json);

} // namespace lunebar::app::ipc
