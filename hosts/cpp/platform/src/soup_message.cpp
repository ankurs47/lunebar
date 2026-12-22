#include "soup_message.hpp"

#include "lunebar/core/error.hpp"

#include <algorithm>
#include <cctype>
#include <format>

namespace lunebar::platform {

namespace {

/// RFC 9110 `token`: what a method and a header name are made of.
bool is_token(std::string_view text) {
    return !text.empty() && std::ranges::all_of(text, [](unsigned char c) {
        return std::isalnum(c) != 0 ||
               std::string_view("!#$%&'*+-.^_`|~").contains(static_cast<char>(c));
    });
}

bool is_field_value(std::string_view text) {
    return std::ranges::none_of(text, [](char c) { return c == '\r' || c == '\n' || c == '\0'; });
}

void check_syntax(const core::HttpRequest& request) {
    if (!is_token(request.method)) {
        throw core::Error::invalid_argument(std::format("not an HTTP method: {}", request.method));
    }
    for (const auto& [name, value] : request.headers) {
        if (!is_token(name)) {
            throw core::Error::invalid_argument(std::format("not a header name: {}", name));
        }
        if (!is_field_value(value)) {
            throw core::Error::invalid_argument(std::format("not a value for header {}", name));
        }
    }
}

} // namespace

std::shared_ptr<SoupMessage> make_soup_message(const core::HttpRequest& request) {
    check_syntax(request);
    std::shared_ptr<SoupMessage> message(
        soup_message_new(request.method.c_str(), request.url.c_str()), [](SoupMessage* m) {
            if (m != nullptr) {
                g_object_unref(m);
            }
        });
    if (!message) {
        throw core::Error::failed(std::format("not a URL: {}", request.url));
    }
    auto* headers = soup_message_get_request_headers(message.get());
    for (const auto& [name, value] : request.headers) {
        soup_message_headers_replace(headers, name.c_str(), value.c_str());
    }
    if (request.body) {
        const auto content_type = core::find_header(request.headers, "content-type");
        GBytes* bytes = g_bytes_new(request.body->data(), request.body->size());
        const std::string type(content_type.value_or(""));
        soup_message_set_request_body_from_bytes(message.get(),
                                                 content_type ? type.c_str() : nullptr, bytes);
        g_bytes_unref(bytes);
    }
    return message;
}

} // namespace lunebar::platform
