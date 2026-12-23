#pragma once

#include "lunebar/services/system/snapshot.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lunebar::services::system {

struct Mount {
    std::string device;
    std::string mount;
    std::string fs;

    bool operator==(const Mount&) const = default;
};

/// The block devices of a mount table, once each at their shortest mount (a btrfs subvolume is not
/// a second disk), by mount path. No pseudo or loop devices.
[[nodiscard]] std::vector<Mount> mounts(std::string_view table);
/// The `\040` escapes of a mount table's field, decoded.
[[nodiscard]] std::string unescape(std::string_view field);
/// What `statvfs` says of the mount; none when it cannot be read.
[[nodiscard]] std::optional<Disk> sizes(const Mount& mount);

} // namespace lunebar::services::system
