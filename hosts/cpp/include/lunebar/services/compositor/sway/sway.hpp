#pragma once

// The Sway backend (`docs/design/capabilities.md`): Sway's i3 IPC on `$SWAYSOCK`
// (sway-ipc(7)). One connection is subscribed to the events; mode and title changes apply in
// place, the rest fetch a new snapshot (`GET_WORKSPACES`, `GET_TREE`, `GET_INPUTS`,
// `GET_BINDING_STATE`), each request and command on a connection of its own.

#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/socket.hpp"
#include "lunebar/services/compositor/backend.hpp"
#include "lunebar/services/compositor/refetch.hpp"
#include "lunebar/services/compositor/sway/ipc.hpp"
#include "lunebar/services/compositor/sway/state.hpp"

#include <memory>
#include <optional>
#include <string>

namespace lunebar::services::compositor::sway {

/// What Sway offers over IPC. It has no scrolling layout or overview, and a dropdown gets no keys
/// (measured).
[[nodiscard]] Caps ipc_caps();

/// The event subscription and the state it keeps up to date, with the lists it publishes.
class Live {
public:
    Live(core::Scheduler& scheduler, core::SocketConnector& connector, std::string socket,
         Items& items);
    Live(const Live&) = delete;
    Live& operator=(const Live&) = delete;

    /// Subscribes to the events, applying each batch of them from then on. Throws `core::Error`
    /// if Sway can't be reached or refuses.
    [[nodiscard]] core::Task<void> listen(std::stop_token stop);
    [[nodiscard]] core::Task<void> first_snapshot(std::stop_token stop) {
        return refetcher_.first_snapshot(std::move(stop));
    }
    [[nodiscard]] Refetcher<Snapshot>& refetcher() noexcept { return refetcher_; }

    [[nodiscard]] std::optional<std::string> workspace_name(const std::string& id) const {
        return state_.workspace_name(id);
    }

private:
    [[nodiscard]] core::Task<Snapshot> fetch(std::stop_token stop);
    void read(std::string_view chunk, const core::Completion<void>& subscription);
    void apply(const std::vector<Message>& messages);
    void publish();

    core::Scheduler& scheduler_;
    core::SocketConnector& connector_;
    std::string socket_;
    Items& items_;
    State state_;
    Frames frames_;
    bool subscribed_ = false;
    /// The stream's bytes weren't Sway's messages: nothing more is read from it.
    bool broken_ = false;
    std::unique_ptr<core::SocketConnection> events_;
    Refetcher<Snapshot> refetcher_;
};

class Sway final : public Backend {
public:
    /// The backend for Sway's socket at `socket` (`$SWAYSOCK`).
    Sway(core::Scheduler& scheduler, core::SocketConnector& connector,
         std::optional<std::string> socket);

    [[nodiscard]] std::string_view name() const noexcept override { return "sway"; }
    [[nodiscard]] core::Task<Caps> start(Wayland wayland, Items& items,
                                         std::stop_token stop) override;
    // Sway names outputs by connector already.
    void outputs_changed() override {}
    [[nodiscard]] std::expected<void, std::string> run(const Command& command) override;
    void stop() override;

private:
    [[nodiscard]] core::Task<void> connect(Items& items, std::stop_token stop);

    core::Scheduler& scheduler_;
    core::SocketConnector& connector_;
    std::optional<std::string> socket_;
    /// While running: the event subscription and the state it keeps.
    std::unique_ptr<Live> live_;
    core::TaskScope commands_;
};

} // namespace lunebar::services::compositor::sway
