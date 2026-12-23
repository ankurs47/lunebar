#pragma once

// Hyprland 0.57's replies, trimmed, and a fake Hyprland to connect to: a request socket that
// answers each request from a table and records it, and an event socket the test writes to.

#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/socket.hpp"

#include <array>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace lunebar::testing {

inline const std::array<std::pair<std::string, std::string>, 6> kHyprlandSnapshot = {{
    {"j/monitors",
     R"([{"id": 0, "name": "DP-1", "description": "", "width": 1920, "height": 1080,
          "activeWorkspace": {"address": "1", "id": 1, "type": "normal", "name": "1"},
          "specialWorkspace": {"address": "", "type": "", "name": ""},
          "scale": 1, "focused": true, "dpmsStatus": true, "disabled": false}])"},
    {"j/workspaces",
     R"([{"address": "3", "id": 3, "type": "normal", "name": "3", "monitor": "DP-1", "monitorID": 0,
          "windows": 1, "hasfullscreen": true, "lastwindow": "0x5653eec7d490"},
         {"address": "1", "id": 1, "type": "normal", "name": "1", "monitor": "DP-1", "monitorID": 0,
          "windows": 1, "hasfullscreen": false, "lastwindow": "0x5653edaa7970"},
         {"id": -1337, "name": "web", "monitor": "DP-1", "monitorID": 0, "windows": 0},
         {"id": -98, "name": "special:magic", "monitor": "DP-1", "monitorID": 0, "windows": 0}])"},
    {"j/clients",
     R"([{"address": "0x5653edaa7970", "mapped": true, "hidden": false, "at": [26, 21],
          "workspace": {"address": "1", "id": 1, "type": "normal", "name": "1"}, "floating": false,
          "monitor": 0, "class": "foot", "title": "foot", "initialClass": "foot", "pid": 2,
          "xwayland": false, "pinned": false, "fullscreen": 0, "fullscreenClient": 0,
          "focusHistoryID": 0},
         {"address": "0x5653eec7d490", "mapped": true, "hidden": false,
          "workspace": {"id": 3, "name": "3"}, "floating": true, "monitor": 0,
          "class": "firefox", "title": "Mozilla Firefox", "fullscreen": 2},
         {"address": "0x5653eec49010", "mapped": false, "hidden": false,
          "workspace": {"id": 1, "name": "1"}, "floating": false, "monitor": 0,
          "class": "", "title": "", "fullscreen": 0}])"},
    {"j/devices",
     R"({"mice": [], "keyboards": [{"address": "0x1", "name": "wl_keyboard", "rules": "",
         "model": "", "layout": "us,de", "variant": "", "options": "", "active_layout_index": 1,
         "active_keymap": "German", "capsLock": false, "numLock": false, "main": true}]})"},
    {"j/activewindow", R"({"address": "0x5653edaa7970", "class": "foot", "title": "foot"})"},
    {"j/submap", "\"default\"\n"},
}};

inline std::vector<std::string> hyprland_replies() {
    std::vector<std::string> replies;
    for (const auto& [query, reply] : kHyprlandSnapshot) {
        replies.push_back(reply);
    }
    return replies;
}

/// Hyprland's two sockets, as `core::SocketConnector` connections that answer on `scheduler`.
class FakeHyprland final : public core::SocketConnector {
public:
    static constexpr auto kRequests = "/run/hypr/test/.socket.sock";
    static constexpr auto kEvents = "/run/hypr/test/.socket2.sock";

    FakeHyprland(core::Scheduler& scheduler, std::string status) : scheduler_(scheduler) {
        replies_["j/status"] = std::move(status);
        for (const auto& [query, reply] : kHyprlandSnapshot) {
            replies_[query] = reply;
        }
    }

    [[nodiscard]] std::unique_ptr<core::SocketConnection>
    connect(std::string path, core::SocketCallbacks callbacks) override {
        auto state = std::make_shared<Connection::State>();
        state->callbacks = std::move(callbacks);
        if (path == kEvents) {
            events_ = state;
        }
        scheduler_.post(
            [state, error = refused_ ? std::optional<std::string>("refused") : std::nullopt] {
                if (state->alive) {
                    state->callbacks.on_ready(error);
                }
            });
        return std::make_unique<Connection>(*this, path == kRequests, state);
    }

    /// What the request socket answers for `query`, from now on.
    void reply(const std::string& query, std::string text) { replies_[query] = std::move(text); }
    /// Refuses every connection from now on.
    void refuse() { refused_ = true; }
    /// Writes `text` on the open event stream.
    void event(std::string_view text) {
        if (const auto state = events_.lock(); state && state->alive) {
            state->callbacks.on_data(text);
        }
    }
    /// The requests the request socket got since the last call, in order.
    [[nodiscard]] std::vector<std::string> take_requests() { return std::exchange(requests_, {}); }
    /// The requests that were not snapshot queries.
    [[nodiscard]] std::vector<std::string> take_commands() {
        std::vector<std::string> commands;
        for (auto& request : take_requests()) {
            if (!request.starts_with("j/")) {
                commands.push_back(std::move(request));
            }
        }
        return commands;
    }
    [[nodiscard]] bool events_open() const {
        const auto state = events_.lock();
        return state && state->alive;
    }

private:
    class Connection final : public core::SocketConnection {
    public:
        struct State {
            core::SocketCallbacks callbacks;
            bool alive = true;
        };

        Connection(FakeHyprland& owner, bool requests, std::shared_ptr<State> state)
            : owner_(owner), requests_(requests), state_(std::move(state)) {}
        ~Connection() override { state_->alive = false; }

        // The request is recorded before the answer, which comes with the end of the connection.
        void write(std::string_view text) override {
            if (!requests_) {
                return;
            }
            owner_.requests_.emplace_back(text);
            const auto found = owner_.replies_.find(std::string(text));
            auto reply = found != owner_.replies_.end() ? found->second : std::string("ok");
            owner_.scheduler_.post([state = state_, reply = std::move(reply)] {
                if (state->alive) {
                    state->callbacks.on_data(reply);
                    state->callbacks.on_end(std::nullopt);
                }
            });
        }

    private:
        FakeHyprland& owner_;
        bool requests_;
        std::shared_ptr<State> state_;
    };

    core::Scheduler& scheduler_;
    std::map<std::string, std::string> replies_;
    std::vector<std::string> requests_;
    std::weak_ptr<Connection::State> events_;
    bool refused_ = false;
};

} // namespace lunebar::testing
