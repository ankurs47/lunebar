#include "lunebar/platform/wayland/globals.hpp"

#include <algorithm>

namespace lunebar::platform::wayland {

const Global* Globals::find(std::string_view interface) const {
    const auto found = std::ranges::find(all_, interface, &Global::interface);
    return found != all_.end() ? &*found : nullptr;
}

} // namespace lunebar::platform::wayland
