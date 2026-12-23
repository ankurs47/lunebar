#pragma once

// A fake Niri to connect to: the first connection is the event stream, which answers
// `"EventStream"` with the snapshot, in the writes it's sent in (keyboard layouts and overview come
// late, so the lists alone mustn't count as the snapshot); every later connection is a request,
// answered with `answer` and recorded.

#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/socket.hpp"

#include <array>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace lunebar::testing {

inline constexpr std::array<std::string_view, 3> kNiriSnapshot = {
    R"({"Ok":"Handled"}
{"WorkspacesChanged":{"workspaces":[{"id":1,"idx":1,"name":null,"output":"DP-2","is_urgent":false,"is_active":true,"is_focused":true,"active_window_id":60}]}}
{"WindowsChanged":{"windows":[{"id":60,"title":"t","app_id":"kitty","pid":1,"workspace_id":1,"is_focused":true,"is_floating":false,"is_urgent":false,"layout":{"pos_in_scrolling_layout":[2,1]}}]}}
)",
    "{\"KeyboardLayoutsChanged\":{\"keyboard_layouts\":{\"names\":[\"English "
    "(US)\"],\"current_idx\":0}}}\n",
    "{\"OverviewOpenedOrClosed\":{\"is_open\":true}}\n",
};

class FakeNiri final : public core::SocketConnector {
public:
    static constexpr auto kSocket = "/run/niri.sock";

    explicit FakeNiri(core::Scheduler& scheduler, std::string answer = "{\"Ok\":\"Handled\"}\n")
        : scheduler_(scheduler), answer_(std::move(answer)) {}

    [[nodiscard]] std::unique_ptr<core::SocketConnection>
    connect(std::string /*path*/, core::SocketCallbacks callbacks) override {
        const auto state = std::make_shared<State>();
        state->callbacks = std::move(callbacks);
        state->events = connections_++ == 0;
        if (state->events) {
            events_ = state;
        }
        scheduler_.post([state, refused = refused_] {
            if (state->alive) {
                state->callbacks.on_ready(refused ? std::optional<std::string>("refused")
                                                  : std::nullopt);
            }
        });
        return std::make_unique<Connection>(*this, state);
    }

    /// Answers with `text` to every request from now on.
    void answer(std::string text) { answer_ = std::move(text); }
    /// Refuses every connection from now on.
    void refuse() { refused_ = true; }
    /// Leaves the event stream without its snapshot.
    void withhold_snapshot() { snapshot_ = false; }
    /// Writes `text` on the event stream.
    void event(std::string_view text) {
        if (const auto state = events_.lock(); state && state->alive) {
            state->callbacks.on_data(text);
        }
    }
    /// Ends the event stream.
    void end_events() {
        if (const auto state = events_.lock(); state && state->alive) {
            state->callbacks.on_end(std::nullopt);
        }
    }
    [[nodiscard]] bool events_open() const {
        const auto state = events_.lock();
        return state && state->alive;
    }
    /// The request lines since the last call, in order.
    [[nodiscard]] std::vector<std::string> take_requests() { return std::exchange(requests_, {}); }
    /// How many connections were made.
    [[nodiscard]] int connections() const noexcept { return connections_; }

private:
    struct State {
        core::SocketCallbacks callbacks;
        bool alive = true;
        bool events = false;
    };

    class Connection final : public core::SocketConnection {
    public:
        Connection(FakeNiri& owner, std::shared_ptr<State> state)
            : owner_(owner), state_(std::move(state)) {}
        ~Connection() override { state_->alive = false; }

        void write(std::string_view text) override {
            if (state_->events) {
                if (owner_.snapshot_) {
                    owner_.send_snapshot(state_);
                }
                return;
            }
            owner_.requests_.emplace_back(text);
            owner_.scheduler_.post([state = state_, answer = owner_.answer_] {
                if (state->alive) {
                    state->callbacks.on_data(answer);
                }
            });
        }

    private:
        FakeNiri& owner_;
        std::shared_ptr<State> state_;
    };

    void send_snapshot(const std::shared_ptr<State>& state) {
        for (const auto chunk : kNiriSnapshot) {
            scheduler_.post([state, chunk] {
                if (state->alive) {
                    state->callbacks.on_data(chunk);
                }
            });
        }
    }

    core::Scheduler& scheduler_;
    std::string answer_;
    std::vector<std::string> requests_;
    std::weak_ptr<State> events_;
    int connections_ = 0;
    bool refused_ = false;
    bool snapshot_ = true;
};

} // namespace lunebar::testing
