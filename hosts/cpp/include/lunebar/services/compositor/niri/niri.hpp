#pragma once

// The Niri backend (`docs/design/capabilities.md`): Niri's JSON IPC on `$NIRI_SOCKET`. One
// connection is given over to the event stream, which sends the full state on connecting and then
// each change; each command opens one of its own.

#include "lunebar/core/async_op.hpp"
#include "lunebar/core/lines.hpp"
#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/socket.hpp"
#include "lunebar/services/compositor/backend.hpp"
#include "lunebar/services/compositor/niri/state.hpp"

#include <chrono>
#include <memory>
#include <optional>
#include <string>

namespace lunebar::services::compositor::niri {

/// What Niri offers over IPC. Its IPC reports no fullscreen state. A dropdown's entry gets keys
/// once the bar asks for them (measured, #70).
[[nodiscard]] Caps ipc_caps();

/// How long a command waits for Niri's answer.
inline constexpr std::chrono::milliseconds kAnswerTimeout{2000};

/// Sends one request on a connection of its own, as `niri msg` does, and waits for the answer. No
/// connection outlives its request, so a closed one can't lose later commands. Throws
/// `core::Error` with Niri's message when it refuses.
[[nodiscard]] core::Task<void> send(core::Scheduler& scheduler, core::SocketConnector& connector,
                                    std::string path, std::string line, std::stop_token stop);

class Niri final : public Backend {
public:
    /// The backend for Niri's socket at `socket` (`$NIRI_SOCKET`).
    Niri(core::Scheduler& scheduler, core::SocketConnector& connector,
         std::optional<std::string> socket);

    [[nodiscard]] std::string_view name() const noexcept override { return "niri"; }
    [[nodiscard]] core::Task<Caps> start(Wayland wayland, Items& items,
                                         std::stop_token stop) override;
    // Niri names outputs by connector already.
    void outputs_changed() override {}
    [[nodiscard]] std::expected<void, std::string> run(const Command& command) override;
    void stop() override;

private:
    /// Applies each batch of events, then publishes the lists once the first snapshot is
    /// complete.
    void read_events(std::string_view lines);

    core::Scheduler& scheduler_;
    core::SocketConnector& connector_;
    std::optional<std::string> socket_;
    Items* items_ = nullptr;
    State state_;
    core::LineSplitter splitter_;
    /// While `start` waits for the first snapshot.
    std::optional<core::Completion<void>> first_snapshot_;
    /// While running: the event stream.
    std::unique_ptr<core::SocketConnection> events_;
    core::TaskScope commands_;
};

} // namespace lunebar::services::compositor::niri
