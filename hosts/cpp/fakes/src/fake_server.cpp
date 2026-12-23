#include "lunebar/fakes/fake_server.hpp"

#include <glibmm/error.h>

#include <algorithm>
#include <cctype>
#include <libsoup/soup.h>
#include <map>

namespace lunebar::fakes {

namespace {

template <typename T> using Owned = std::unique_ptr<T, decltype(&g_object_unref)>;

std::string lowered(std::string text) {
    std::ranges::transform(text, text.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

const std::string* find_header(const core::StringPairs& headers, std::string_view name) {
    const auto found = std::ranges::find_if(headers, [&](const auto& header) {
        return lowered(header.first) == lowered(std::string(name));
    });
    return found == headers.end() ? nullptr : &found->second;
}

Hit hit_of(SoupServerMessage* message, const char* path) {
    Hit hit{.method = soup_server_message_get_method(message),
            .path = path,
            .query = {},
            .headers = {},
            .body = {}};
    if (const auto* const query = g_uri_get_query(soup_server_message_get_uri(message))) {
        hit.query = query;
    }
    SoupMessageHeadersIter iter;
    const char* name = nullptr;
    const char* value = nullptr;
    soup_message_headers_iter_init(&iter, soup_server_message_get_request_headers(message));
    while (soup_message_headers_iter_next(&iter, &name, &value) != FALSE) {
        hit.headers.emplace_back(lowered(name), value);
    }
    if (auto* const body = soup_server_message_get_request_body(message);
        body != nullptr && body->data != nullptr) {
        hit.body.assign(body->data, static_cast<std::size_t>(body->length));
    }
    return hit;
}

bool unchanged(SoupServerMessage* message, const Route& route) {
    const auto* const tag = find_header(route.headers, "etag");
    const auto* const asked = soup_message_headers_get_one(
        soup_server_message_get_request_headers(message), "If-None-Match");
    return tag != nullptr && asked != nullptr && *tag == asked;
}

void answer(SoupServerMessage* message, const Route* route) {
    if (route == nullptr) {
        soup_server_message_set_status(message, SOUP_STATUS_NOT_FOUND, nullptr);
        return;
    }
    auto* const sent = soup_server_message_get_response_headers(message);
    for (const auto& [name, value] : route->headers) {
        soup_message_headers_append(sent, name.c_str(), value.c_str());
    }
    if (unchanged(message, *route)) {
        soup_server_message_set_status(message, SOUP_STATUS_NOT_MODIFIED, nullptr);
        return;
    }
    soup_server_message_set_status(message, route->status, nullptr);
    const auto* const type = find_header(route->headers, "content-type");
    soup_server_message_set_response(message, type != nullptr ? type->c_str() : "text/plain",
                                     SOUP_MEMORY_COPY, route->body.data(), route->body.size());
}

} // namespace

struct FakeServer::State {
    Owned<SoupServer> server{soup_server_new(nullptr, nullptr), &g_object_unref};
    std::map<std::string, Route> routes;
    std::vector<Hit> hits;
    std::vector<SoupWebsocketConnection*> sockets;

    ~State() {
        for (auto* const socket : sockets) {
            g_object_unref(socket);
        }
    }

    /// The sockets that are still open, forgetting the rest.
    std::vector<SoupWebsocketConnection*> open() {
        std::erase_if(sockets, [](SoupWebsocketConnection* socket) {
            const bool closed =
                soup_websocket_connection_get_state(socket) != SOUP_WEBSOCKET_STATE_OPEN;
            if (closed) {
                g_object_unref(socket);
            }
            return closed;
        });
        return sockets;
    }
};

FakeServer::FakeServer() : state_(std::make_unique<State>()) {
    auto* const state = state_.get();
    soup_server_add_handler(
        state->server.get(), nullptr,
        [](SoupServer*, SoupServerMessage* message, const char* path, GHashTable*, gpointer data) {
            auto& self = *static_cast<State*>(data);
            self.hits.push_back(hit_of(message, path));
            const auto found = self.routes.find(path);
            answer(message, found == self.routes.end() ? nullptr : &found->second);
        },
        state, nullptr);
    soup_server_add_websocket_handler(
        state->server.get(), kWebSocketPath, nullptr, nullptr,
        [](SoupServer*, SoupServerMessage* message, const char* path,
           SoupWebsocketConnection* connection, gpointer data) {
            auto& self = *static_cast<State*>(data);
            self.hits.push_back(hit_of(message, path));
            g_signal_connect(
                connection, "message",
                G_CALLBACK(+[](SoupWebsocketConnection* socket, gint, GBytes* bytes, gpointer) {
                    gsize size = 0;
                    const auto* const sent =
                        static_cast<const char*>(g_bytes_get_data(bytes, &size));
                    const std::string text(sent, size);
                    if (soup_websocket_connection_get_state(socket) == SOUP_WEBSOCKET_STATE_OPEN &&
                        !text.contains(kSilent)) {
                        soup_websocket_connection_send_text(socket, text.c_str());
                    }
                }),
                nullptr);
            self.sockets.push_back(SOUP_WEBSOCKET_CONNECTION(g_object_ref(connection)));
        },
        state, nullptr);
    GError* error = nullptr;
    if (soup_server_listen_local(state->server.get(), 0, SOUP_SERVER_LISTEN_IPV4_ONLY, &error) ==
        FALSE) {
        throw Glib::Error(error);
    }
}

FakeServer::~FakeServer() {
    soup_server_disconnect(state_->server.get());
}

std::string FakeServer::url() const {
    auto* const uris = soup_server_get_uris(state_->server.get());
    const auto port = uris != nullptr ? g_uri_get_port(static_cast<GUri*>(uris->data)) : 0;
    g_slist_free_full(uris, reinterpret_cast<GDestroyNotify>(g_uri_unref));
    return "http://127.0.0.1:" + std::to_string(port);
}

void FakeServer::route(std::string path, Route route) {
    state_->routes.insert_or_assign(std::move(path), std::move(route));
}

std::vector<Hit> FakeServer::hits() const {
    return state_->hits;
}

void FakeServer::push(const std::string& text) {
    for (auto* const socket : state_->open()) {
        soup_websocket_connection_send_text(socket, text.c_str());
    }
}

void FakeServer::close_sockets(unsigned short code) {
    for (auto* const socket : state_->open()) {
        soup_websocket_connection_close(socket, code, nullptr);
    }
}

} // namespace lunebar::fakes
