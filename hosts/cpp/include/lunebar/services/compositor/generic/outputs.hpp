#pragma once

// What the generic backend's models share: outputs are named by connector, which the protocols
// don't say, and a protocol's enter/leave events keep a set.

#include <algorithm>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace lunebar::services::compositor::generic {

/// The connector name of each `wl_output`, by protocol id.
using Connectors = std::map<std::uint32_t, std::string>;

/// Where the connectors come from: GDK's monitors name them, and learn them after the protocols
/// name the outputs, so they are asked for on each publish.
using ConnectorsSource = std::function<Connectors()>;

/// `item` in `list` (last) when `present`, else not in it.
inline void toggle(std::vector<std::uint32_t>& list, std::uint32_t item, bool present) {
    std::erase(list, item);
    if (present) {
        list.push_back(item);
    }
}

} // namespace lunebar::services::compositor::generic
