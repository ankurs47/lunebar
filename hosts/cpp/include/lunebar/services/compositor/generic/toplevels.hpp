#pragma once

// Windows from wlr-foreign-toplevel-management. `Toplevels` applies each handle's events and
// commits them on that handle's `done`, as the protocol asks. It knows no workspaces.

#include "lunebar/services/compositor/generic/outputs.hpp"
#include "lunebar/services/compositor/items.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lunebar::services::compositor::generic {

/// `state` values of a toplevel handle.
inline constexpr std::uint32_t kActivated = 2;
inline constexpr std::uint32_t kFullscreen = 3;

class Toplevels {
public:
    void created(std::uint32_t handle);
    void closed(std::uint32_t handle);
    void set_title(std::uint32_t handle, std::string title);
    void set_app_id(std::uint32_t handle, std::string app_id);
    void set_output(std::uint32_t handle, std::uint32_t output, bool entered);
    void set_states(std::uint32_t handle, std::vector<std::uint32_t> states);
    /// A handle's `done`: its pending changes take effect together.
    void done(std::uint32_t handle);

    /// The protocol id of the handle of the window with Lunebar's `id`.
    [[nodiscard]] std::optional<std::uint32_t> handle_of(const std::string& id) const;
    /// The windows that have had their first `done`, oldest first.
    [[nodiscard]] std::vector<Window> list(const Connectors& connectors) const;

private:
    struct Fields {
        std::string title;
        std::string app_id;
        std::vector<std::uint32_t> outputs;
        std::vector<std::uint32_t> states;
    };

    struct Toplevel {
        std::uint32_t handle = 0;
        std::string id;
        Fields pending;
        /// None until the first `done`.
        std::optional<Fields> current;
    };

    [[nodiscard]] Fields* pending_of(std::uint32_t handle);

    std::vector<Toplevel> toplevels_;
    // Ids are Lunebar's: the protocol has none, and handle ids are reused.
    std::uint64_t next_id_ = 0;
};

} // namespace lunebar::services::compositor::generic
