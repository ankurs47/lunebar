#pragma once

// A fake Sway to connect to: answers each query from `replies` (as Sway 1.12 sends them,
// trimmed), records commands, and keeps the subscribed connection for the test to send events on.

#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/socket.hpp"
#include "lunebar/services/compositor/sway/ipc.hpp"
#include "lunebar/services/compositor/sway/messages.hpp"

#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace lunebar::testing {

inline constexpr auto kSwayWorkspaces = R"([
    {"id":4,"type":"workspace","name":"1","num":1,"output":"HEADLESS-1","focused":true,"visible":true,"urgent":false},
    {"id":6,"type":"workspace","name":"2","num":2,"output":"HEADLESS-1","focused":false,"visible":false,"urgent":true},
    {"id":9,"type":"workspace","name":"web","num":-1,"output":"HEADLESS-2","focused":false,"visible":true,"urgent":false}])";

inline constexpr auto kSwayTree = R"({"id":1,"type":"root","name":"root","nodes":[
    {"id":2147483647,"type":"output","name":"__i3","nodes":[
        {"id":2147483646,"type":"workspace","name":"__i3_scratch","nodes":[],"floating_nodes":[
            {"id":20,"type":"floating_con","name":"hidden","app_id":"foot","pid":3}]}]},
    {"id":3,"type":"output","name":"HEADLESS-1","nodes":[
        {"id":4,"type":"workspace","name":"1","nodes":[
            {"id":5,"type":"con","name":"foot","app_id":"foot","pid":1,"focused":true,
             "urgent":false,"fullscreen_mode":0,"shell":"xdg_shell","window_properties":null,
             "nodes":[],"floating_nodes":[]}],
         "floating_nodes":[
            {"id":8,"type":"floating_con","name":"GIMP","app_id":null,"pid":2,"fullscreen_mode":1,
             "shell":"xwayland","window_properties":{"class":"Gimp","instance":"gimp"}}]},
        {"id":6,"type":"workspace","name":"2","nodes":[
            {"id":10,"type":"con","name":null,"layout":"splitv","nodes":[
                {"id":11,"type":"con","name":"mail","app_id":"thunderbird","pid":4,"urgent":true}]}],
         "floating_nodes":[]}]},
    {"id":7,"type":"output","name":"HEADLESS-2","nodes":[
        {"id":9,"type":"workspace","name":"web","nodes":[],"floating_nodes":[]}]}]})";

inline constexpr auto kSwayInputs = R"json([
    {"identifier":"0:0:pointer","name":"pointer","type":"pointer"},
    {"identifier":"1:1:keyboard","name":"keyboard","type":"keyboard",
     "xkb_layout_names":["English (US)","German"],"xkb_active_layout_name":"German",
     "xkb_active_layout_index":1}])json";

inline constexpr auto kSwayBindingState = R"({"name":"default"})";

/// The replies to the snapshot's queries, in `kQueries`' order.
inline std::vector<std::string> sway_replies() {
    return {kSwayWorkspaces, kSwayTree, kSwayInputs, kSwayBindingState};
}

class FakeSway final : public core::SocketConnector {
public:
    static constexpr auto kSocket = "/run/sway-ipc.sock";

    explicit FakeSway(core::Scheduler& scheduler, std::string outcome = R"([{"success":true}])")
        : scheduler_(scheduler), outcome_(std::move(outcome)) {
        const auto replies = sway_replies();
        for (std::size_t each = 0; each < replies.size(); ++each) {
            replies_[services::compositor::sway::kQueries[each]] = replies[each];
        }
    }

    [[nodiscard]] std::unique_ptr<core::SocketConnection>
    connect(std::string /*path*/, core::SocketCallbacks callbacks) override {
        ++connections_;
        const auto state = std::make_shared<State>();
        state->callbacks = std::move(callbacks);
        scheduler_.post([state, refused = refused_] {
            if (state->alive) {
                state->callbacks.on_ready(refused ? std::optional<std::string>("refused")
                                                  : std::nullopt);
            }
        });
        return std::make_unique<Connection>(*this, state);
    }

    /// Replaces the reply to `query` from now on.
    void set_reply(std::uint32_t query, std::string reply) { replies_[query] = std::move(reply); }
    /// Refuses every connection from now on.
    void refuse() { refused_ = true; }
    /// Refuses the subscription from now on.
    void refuse_subscription() { subscription_ = R"({"success":false})"; }
    /// Stays silent to every request from now on.
    void go_quiet() { quiet_ = true; }
    /// Writes `kind`'s message on the subscribed connection.
    void event(std::uint32_t kind, std::string_view payload) {
        if (const auto state = events_.lock(); state && state->alive) {
            state->callbacks.on_data(services::compositor::sway::frame(kind, payload));
        }
    }
    /// Writes raw bytes on the subscribed connection.
    void event_bytes(std::string_view bytes) {
        if (const auto state = events_.lock(); state && state->alive) {
            state->callbacks.on_data(bytes);
        }
    }
    [[nodiscard]] bool events_open() const {
        const auto state = events_.lock();
        return state && state->alive;
    }
    /// The commands run since the last call, in order.
    [[nodiscard]] std::vector<std::string> take_commands() { return std::exchange(commands_, {}); }
    [[nodiscard]] int connections() const noexcept { return connections_; }

private:
    struct State {
        core::SocketCallbacks callbacks;
        services::compositor::sway::Frames frames;
        bool alive = true;
    };

    class Connection final : public core::SocketConnection {
    public:
        Connection(FakeSway& owner, std::shared_ptr<State> state)
            : owner_(owner), state_(std::move(state)) {}
        ~Connection() override { state_->alive = false; }

        void write(std::string_view text) override {
            const auto messages = state_->frames.push(text);
            for (const auto& message :
                 messages.value_or(std::vector<services::compositor::sway::Message>())) {
                owner_.answer(state_, message);
            }
        }

    private:
        FakeSway& owner_;
        std::shared_ptr<State> state_;
    };

    void answer(const std::shared_ptr<State>& state,
                const services::compositor::sway::Message& request) {
        namespace sway = services::compositor::sway;
        if (quiet_) {
            return;
        }
        std::string reply;
        if (request.kind == sway::kSubscribe) {
            reply = subscription_;
            events_ = state;
        } else if (request.kind == sway::kRunCommand) {
            commands_.push_back(request.payload);
            reply = outcome_;
        } else {
            reply = replies_[request.kind];
        }
        scheduler_.post([state, kind = request.kind, reply = std::move(reply)] {
            if (state->alive) {
                state->callbacks.on_data(services::compositor::sway::frame(kind, reply));
            }
        });
    }

    core::Scheduler& scheduler_;
    std::string outcome_;
    std::string subscription_ = R"({"success":true})";
    std::map<std::uint32_t, std::string> replies_;
    std::vector<std::string> commands_;
    std::weak_ptr<State> events_;
    int connections_ = 0;
    bool refused_ = false;
    bool quiet_ = false;
};

} // namespace lunebar::testing
