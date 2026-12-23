#pragma once

// The Hyprland backend (`docs/design/capabilities.md`): Hyprland's two sockets in
// `$XDG_RUNTIME_DIR/hypr/$HYPRLAND_INSTANCE_SIGNATURE/`. The event stream (`.socket2.sock`) says
// what changed; a few events apply in place, the rest make the backend fetch a new snapshot over
// the request socket (`.socket.sock`), which takes one request per connection.

#include "lunebar/core/lines.hpp"
#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/socket.hpp"
#include "lunebar/services/compositor/backend.hpp"
#include "lunebar/services/compositor/hyprland/requests.hpp"
#include "lunebar/services/compositor/hyprland/state.hpp"
#include "lunebar/services/compositor/refetch.hpp"

#include <chrono>
#include <memory>
#include <optional>
#include <string>

namespace lunebar::services::compositor::hyprland {

/// What Hyprland offers over IPC. Its IPC reports no scrolling-layout columns. A dropdown and its
/// entries get keys (measured).
[[nodiscard]] Caps ipc_caps();

/// How long one request may take.
inline constexpr std::chrono::milliseconds kAnswerTimeout{2000};

/// Sends `request` on a connection of its own to `path` and reads the answer to its end, as
/// `hyprctl` does. Throws `core::Error` naming `path`.
[[nodiscard]] core::Task<std::string> ask(core::Scheduler& scheduler,
                                          core::SocketConnector& connector, std::string path,
                                          std::string request, std::stop_token stop);

/// Runs one command request; Hyprland answers `ok` or says what went wrong, which is the error.
[[nodiscard]] core::Task<void> dispatch(core::Scheduler& scheduler,
                                        core::SocketConnector& connector, std::string path,
                                        std::string request, std::stop_token stop);

/// The event stream and the state it keeps up to date, with the lists it publishes.
class Live {
public:
    Live(core::Scheduler& scheduler, core::SocketConnector& connector, std::string requests,
         Items& items);

    Live(const Live&) = delete;
    Live& operator=(const Live&) = delete;

    /// Opens the event stream at `path`, applying each batch of events. Throws `core::Error` if
    /// it can't connect.
    [[nodiscard]] core::Task<void> listen(std::string path, std::stop_token stop);
    [[nodiscard]] core::Task<void> first_snapshot(std::stop_token stop) {
        return refetcher_.first_snapshot(std::move(stop));
    }
    [[nodiscard]] Refetcher<Snapshot>& refetcher() noexcept { return refetcher_; }

private:
    [[nodiscard]] core::Task<Snapshot> fetch(std::stop_token stop);
    void apply(std::string_view lines);
    void publish();

    core::Scheduler& scheduler_;
    core::SocketConnector& connector_;
    std::string requests_;
    Items& items_;
    State state_;
    core::LineSplitter splitter_;
    std::unique_ptr<core::SocketConnection> events_;
    Refetcher<Snapshot> refetcher_;
};

class Hyprland final : public Backend {
public:
    /// The backend for the instance `signature` (`$HYPRLAND_INSTANCE_SIGNATURE`) under `runtime`
    /// (`$XDG_RUNTIME_DIR`).
    Hyprland(core::Scheduler& scheduler, core::SocketConnector& connector,
             std::optional<std::string> runtime, std::optional<std::string> signature);

    [[nodiscard]] std::string_view name() const noexcept override { return "hyprland"; }
    [[nodiscard]] core::Task<Caps> start(Wayland wayland, Items& items,
                                         std::stop_token stop) override;
    // Hyprland names monitors by connector already.
    void outputs_changed() override {}
    [[nodiscard]] std::expected<void, std::string> run(const Command& command) override;
    void stop() override;

    [[nodiscard]] Syntax syntax() const noexcept { return syntax_; }

private:
    struct Sockets {
        std::string requests;
        std::string events;
    };

    [[nodiscard]] core::Task<void> connect(Items& items, std::stop_token stop);

    core::Scheduler& scheduler_;
    core::SocketConnector& connector_;
    std::optional<Sockets> sockets_;
    Syntax syntax_ = Syntax::Hyprlang;
    /// While running: the event stream and the state it keeps.
    std::unique_ptr<Live> live_;
    core::TaskScope commands_;
};

} // namespace lunebar::services::compositor::hyprland
