#include "fake_http.hpp"

#include "lunebar/contract/host_error.hpp"

#include <glibmm/error.h>

#include <limits>

namespace lunebar::app {

using contract::HostError;
using contract::Value;

namespace {

core::StringPairs header_pairs(const Value& headers) {
    core::StringPairs pairs;
    if (const auto* const object = headers.as_object()) {
        for (const auto& [name, value] : *object) {
            if (const auto text = value.as_str()) {
                pairs.emplace_back(name, std::string(*text));
            }
        }
    }
    return pairs;
}

Value hit_value(const fakes::Hit& hit) {
    contract::ValueObject headers;
    for (const auto& [name, value] : hit.headers) {
        headers.emplace_back(name, Value(value));
    }
    return Value::object({{"method", Value(hit.method)},
                          {"path", Value(hit.path)},
                          {"query", Value(hit.query)},
                          {"headers", Value::object(std::move(headers))},
                          {"body", Value(hit.body)}});
}

} // namespace

fakes::FakeServer& FakeHttp::server() {
    if (!server_) {
        try {
            server_ = std::make_unique<fakes::FakeServer>();
        } catch (const Glib::Error& error) {
            throw HostError::failed(error.what());
        }
    }
    return *server_;
}

Value FakeHttp::url() {
    return {server().url()};
}

void FakeHttp::route(const std::string& path, const Value& route) {
    fakes::Route made;
    if (const auto status = route.get("status").as_u32()) {
        made.status = *status;
    }
    made.headers = header_pairs(route.get("headers"));
    if (const auto body = route.get("body").as_str()) {
        made.body = std::string(*body);
    }
    server().route(path, std::move(made));
}

Value FakeHttp::hits() {
    contract::ValueArray made;
    for (const auto& hit : server().hits()) {
        made.push_back(hit_value(hit));
    }
    return Value::array(std::move(made));
}

void FakeHttp::push(const std::string& text) {
    server().push(text);
}

void FakeHttp::close_sockets(std::uint32_t code) {
    if (code > std::numeric_limits<unsigned short>::max()) {
        throw HostError::invalid("a close code");
    }
    server().close_sockets(static_cast<unsigned short>(code));
}

} // namespace lunebar::app
