#include "lunebar/platform/soup_http_client.hpp"

#include "lunebar/core/error.hpp"
#include "lunebar/platform/gio_call.hpp"

#include <giomm/asyncresult.h>
#include <glibmm/error.h>

#include <algorithm>
#include <cctype>
#include <format>
#include <libsoup/soup.h>

namespace lunebar::platform {

namespace {

template <typename T> struct Unref {
    void operator()(T* object) const noexcept { g_object_unref(object); }
};
template <typename T> using Owned = std::unique_ptr<T, Unref<T>>;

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

/// libsoup asserts on a bad method or header, so they are checked first.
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

std::shared_ptr<SoupMessage> make_message(const core::HttpRequest& request) {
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

void collect_header(const char* name, const char* value, gpointer out) {
    std::string key(name);
    std::ranges::transform(key, key.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    static_cast<std::vector<std::pair<std::string, std::string>>*>(out)->emplace_back(
        std::move(key), value);
}

/// Hands a GIO-style result to a giomm slot, from a C API that wants a `GAsyncReadyCallback`.
void ready(GObject* /*source*/, GAsyncResult* result, gpointer data) {
    const std::unique_ptr<Gio::SlotAsyncReady> slot(static_cast<Gio::SlotAsyncReady*>(data));
    auto wrapped = Glib::wrap(result, true);
    (*slot)(wrapped);
}

} // namespace

struct SoupHttpClient::State {
    Owned<SoupSession> session;
    Owned<SoupCache> cache;
};

SoupHttpClient::SoupHttpClient(core::Scheduler& scheduler, std::string user_agent,
                               const std::optional<std::filesystem::path>& cache_dir)
    : scheduler_(scheduler), state_(std::make_shared<State>()) {
    state_->session.reset(soup_session_new_with_options("user-agent", user_agent.c_str(), nullptr));
    if (cache_dir) {
        state_->cache.reset(soup_cache_new(cache_dir->c_str(), SOUP_CACHE_SINGLE_USER));
        soup_cache_set_max_size(state_->cache.get(), kCacheBytes);
        soup_cache_load(state_->cache.get());
        soup_session_add_feature(state_->session.get(), SOUP_SESSION_FEATURE(state_->cache.get()));
    }
}

SoupHttpClient::~SoupHttpClient() {
    if (state_->cache) {
        soup_cache_dump(state_->cache.get());
    }
}

void SoupHttpClient::flush_cache() {
    if (state_->cache) {
        soup_cache_flush(state_->cache.get());
    }
}

core::Task<core::HttpResponse> SoupHttpClient::send(core::HttpRequest request,
                                                    std::stop_token stop) {
    const auto message = make_message(request);
    const auto state = state_;
    std::string body;
    try {
        body = co_await gio_call(
            scheduler_, request.timeout, std::move(stop),
            [state, message](const Gio::SlotAsyncReady& slot,
                             const Glib::RefPtr<Gio::Cancellable>& cancel) {
                soup_session_send_and_read_async(state->session.get(), message.get(),
                                                 G_PRIORITY_DEFAULT, cancel->gobj(), &ready,
                                                 new Gio::SlotAsyncReady(slot));
            },
            [state](const Glib::RefPtr<Gio::AsyncResult>& result) {
                GError* error = nullptr;
                GBytes* bytes =
                    soup_session_send_and_read_finish(state->session.get(), result->gobj(), &error);
                if (error != nullptr) {
                    Glib::Error::throw_exception(error);
                }
                gsize size = 0;
                const auto* data = static_cast<const char*>(g_bytes_get_data(bytes, &size));
                std::string text(data == nullptr ? "" : data, size);
                g_bytes_unref(bytes);
                return text;
            });
    } catch (const core::Error& error) {
        if (error.kind() == core::ErrorKind::TimedOut) {
            throw core::Error::timed_out(std::format(
                "timed out after {} s", std::chrono::duration<double>(request.timeout).count()));
        }
        throw;
    }
    core::HttpResponse response;
    response.status = soup_message_get_status(message.get());
    // Null for an HTTP/2 answer with a status that has no standard phrase.
    const char* reason = soup_message_get_reason_phrase(message.get());
    response.reason = reason != nullptr ? reason : "";
    soup_message_headers_foreach(soup_message_get_response_headers(message.get()), &collect_header,
                                 &response.headers);
    response.body = std::move(body);
    co_return response;
}

} // namespace lunebar::platform
