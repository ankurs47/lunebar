#include "lunebar/services/compositor/generic/toplevels.hpp"

#include <algorithm>

namespace lunebar::services::compositor::generic {

void Toplevels::created(std::uint32_t handle) {
    Toplevel toplevel;
    toplevel.handle = handle;
    toplevel.id = std::to_string(++next_id_);
    toplevels_.push_back(std::move(toplevel));
}

void Toplevels::closed(std::uint32_t handle) {
    std::erase_if(toplevels_, [handle](const Toplevel& each) { return each.handle == handle; });
}

void Toplevels::set_title(std::uint32_t handle, std::string title) {
    if (auto* fields = pending_of(handle)) {
        fields->title = std::move(title);
    }
}

void Toplevels::set_app_id(std::uint32_t handle, std::string app_id) {
    if (auto* fields = pending_of(handle)) {
        fields->app_id = std::move(app_id);
    }
}

void Toplevels::set_output(std::uint32_t handle, std::uint32_t output, bool entered) {
    if (auto* fields = pending_of(handle)) {
        toggle(fields->outputs, output, entered);
    }
}

void Toplevels::set_states(std::uint32_t handle, std::vector<std::uint32_t> states) {
    if (auto* fields = pending_of(handle)) {
        fields->states = std::move(states);
    }
}

void Toplevels::done(std::uint32_t handle) {
    if (auto* fields = pending_of(handle)) {
        const auto found = std::ranges::find(toplevels_, handle, &Toplevel::handle);
        found->current = *fields;
    }
}

std::optional<std::uint32_t> Toplevels::handle_of(const std::string& id) const {
    const auto found = std::ranges::find(toplevels_, id, &Toplevel::id);
    if (found == toplevels_.end()) {
        return std::nullopt;
    }
    return found->handle;
}

std::vector<Window> Toplevels::list(const Connectors& connectors) const {
    std::vector<Window> windows;
    for (const auto& each : toplevels_) {
        if (!each.current) {
            continue;
        }
        const auto& fields = *each.current;
        Window window;
        window.id = each.id;
        window.title = fields.title;
        window.app_id = fields.app_id;
        if (!fields.outputs.empty()) {
            if (const auto found = connectors.find(fields.outputs.front());
                found != connectors.end()) {
                window.output = found->second;
            }
        }
        window.focused = std::ranges::contains(fields.states, kActivated);
        window.fullscreen = std::ranges::contains(fields.states, kFullscreen);
        windows.push_back(std::move(window));
    }
    return windows;
}

Toplevels::Fields* Toplevels::pending_of(std::uint32_t handle) {
    const auto found = std::ranges::find(toplevels_, handle, &Toplevel::handle);
    return found == toplevels_.end() ? nullptr : &found->pending;
}

} // namespace lunebar::services::compositor::generic
