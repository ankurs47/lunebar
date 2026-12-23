#pragma once

// Workspaces from ext-workspace-v1. `Workspaces` applies the protocol's events, keyed by each
// handle's protocol id, and commits them on the manager's `done`, as the protocol asks.

#include "lunebar/services/compositor/generic/outputs.hpp"
#include "lunebar/services/compositor/items.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lunebar::services::compositor::generic {

/// The bits of a workspace handle's `state`.
inline constexpr std::uint32_t kActive = 1;
inline constexpr std::uint32_t kUrgent = 2;
inline constexpr std::uint32_t kHidden = 4;

class Workspaces {
public:
    void group_created(std::uint32_t handle);
    void group_removed(std::uint32_t handle);
    void group_output(std::uint32_t handle, std::uint32_t output, bool entered);
    void group_workspace(std::uint32_t handle, std::uint32_t workspace, bool entered);
    void created(std::uint32_t handle);
    void removed(std::uint32_t handle);
    void set_id(std::uint32_t handle, std::string id);
    void set_name(std::uint32_t handle, std::string name);
    void set_coordinates(std::uint32_t handle, std::vector<std::uint32_t> coordinates);
    void set_state(std::uint32_t handle, std::uint32_t state);
    /// The manager's `done`: the pending changes take effect together.
    void done() { current_ = pending_; }

    /// The protocol id of the handle of the workspace with this `id`.
    [[nodiscard]] std::optional<std::uint32_t> handle_of(const std::string& id) const;
    /// The committed workspaces, by output, then position; hidden ones left out.
    [[nodiscard]] std::vector<Workspace> list(const Connectors& connectors) const;

private:
    struct Group {
        std::uint32_t handle = 0;
        std::vector<std::uint32_t> outputs;
        std::vector<std::uint32_t> workspaces;
    };

    struct Raw {
        std::uint32_t handle = 0;
        std::optional<std::string> id;
        std::string name;
        std::vector<std::uint32_t> coordinates;
        std::uint32_t state = 0;
    };

    struct Snapshot {
        std::vector<Group> groups;
        std::vector<Raw> workspaces;
    };

    [[nodiscard]] Group* group_of(std::uint32_t handle);
    [[nodiscard]] Raw* raw_of(std::uint32_t handle);
    [[nodiscard]] std::vector<const Raw*> in_order(const std::vector<std::uint32_t>& handles) const;

    Snapshot pending_;
    Snapshot current_;
};

} // namespace lunebar::services::compositor::generic
