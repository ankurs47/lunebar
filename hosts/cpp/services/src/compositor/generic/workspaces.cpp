#include "lunebar/services/compositor/generic/workspaces.hpp"

#include <algorithm>

namespace lunebar::services::compositor::generic {

namespace {

// The protocol's id if it gives one, else the handle's.
template <typename Raw> std::string id_of(const Raw& raw) {
    return raw.id.value_or(std::to_string(raw.handle));
}

template <typename Raw>
void describe(std::vector<Workspace>& items, const std::vector<const Raw*>& raws,
              const std::optional<std::string>& output) {
    std::uint32_t index = 0;
    for (const auto* raw : raws) {
        Workspace workspace;
        workspace.id = id_of(*raw);
        workspace.index = ++index;
        if (!raw->name.empty()) {
            workspace.name = raw->name;
        }
        workspace.output = output;
        workspace.active = (raw->state & kActive) != 0;
        workspace.urgent = (raw->state & kUrgent) != 0;
        items.push_back(std::move(workspace));
    }
}

} // namespace

void Workspaces::group_created(std::uint32_t handle) {
    Group group;
    group.handle = handle;
    pending_.groups.push_back(std::move(group));
}

void Workspaces::group_removed(std::uint32_t handle) {
    std::erase_if(pending_.groups, [handle](const Group& each) { return each.handle == handle; });
}

void Workspaces::group_output(std::uint32_t handle, std::uint32_t output, bool entered) {
    if (auto* group = group_of(handle)) {
        toggle(group->outputs, output, entered);
    }
}

void Workspaces::group_workspace(std::uint32_t handle, std::uint32_t workspace, bool entered) {
    if (auto* group = group_of(handle)) {
        toggle(group->workspaces, workspace, entered);
    }
}

void Workspaces::created(std::uint32_t handle) {
    Raw raw;
    raw.handle = handle;
    pending_.workspaces.push_back(std::move(raw));
}

void Workspaces::removed(std::uint32_t handle) {
    std::erase_if(pending_.workspaces, [handle](const Raw& each) { return each.handle == handle; });
    for (auto& group : pending_.groups) {
        std::erase(group.workspaces, handle);
    }
}

void Workspaces::set_id(std::uint32_t handle, std::string id) {
    if (auto* raw = raw_of(handle)) {
        raw->id = std::move(id);
    }
}

void Workspaces::set_name(std::uint32_t handle, std::string name) {
    if (auto* raw = raw_of(handle)) {
        raw->name = std::move(name);
    }
}

void Workspaces::set_coordinates(std::uint32_t handle, std::vector<std::uint32_t> coordinates) {
    if (auto* raw = raw_of(handle)) {
        raw->coordinates = std::move(coordinates);
    }
}

void Workspaces::set_state(std::uint32_t handle, std::uint32_t state) {
    if (auto* raw = raw_of(handle)) {
        raw->state = state;
    }
}

std::optional<std::uint32_t> Workspaces::handle_of(const std::string& id) const {
    const auto found = std::ranges::find_if(current_.workspaces,
                                            [&](const Raw& each) { return id_of(each) == id; });
    if (found == current_.workspaces.end()) {
        return std::nullopt;
    }
    return found->handle;
}

std::vector<Workspace> Workspaces::list(const Connectors& connectors) const {
    std::vector<std::uint32_t> grouped;
    std::vector<Workspace> items;
    for (const auto& group : current_.groups) {
        grouped.insert(grouped.end(), group.workspaces.begin(), group.workspaces.end());
        std::optional<std::string> output;
        if (!group.outputs.empty()) {
            if (const auto found = connectors.find(group.outputs.front());
                found != connectors.end()) {
                output = found->second;
            }
        }
        describe(items, in_order(group.workspaces), output);
    }
    std::vector<std::uint32_t> ungrouped;
    for (const auto& raw : current_.workspaces) {
        if (!std::ranges::contains(grouped, raw.handle)) {
            ungrouped.push_back(raw.handle);
        }
    }
    describe(items, in_order(ungrouped), std::nullopt);
    return items;
}

// The visible workspaces among `handles`, by coordinates, else in the order they were created.
std::vector<const Workspaces::Raw*>
Workspaces::in_order(const std::vector<std::uint32_t>& handles) const {
    std::vector<const Raw*> raws;
    for (const auto& raw : current_.workspaces) {
        if (std::ranges::contains(handles, raw.handle) && (raw.state & kHidden) == 0) {
            raws.push_back(&raw);
        }
    }
    std::ranges::stable_sort(raws, {}, &Raw::coordinates);
    return raws;
}

Workspaces::Group* Workspaces::group_of(std::uint32_t handle) {
    const auto found = std::ranges::find(pending_.groups, handle, &Group::handle);
    return found == pending_.groups.end() ? nullptr : &*found;
}

Workspaces::Raw* Workspaces::raw_of(std::uint32_t handle) {
    const auto found = std::ranges::find(pending_.workspaces, handle, &Raw::handle);
    return found == pending_.workspaces.end() ? nullptr : &*found;
}

} // namespace lunebar::services::compositor::generic
