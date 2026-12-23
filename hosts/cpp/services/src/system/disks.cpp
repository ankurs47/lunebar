#include "lunebar/services/system/disks.hpp"

#include <algorithm>
#include <charconv>
#include <ranges>
#include <sys/statvfs.h>

namespace lunebar::services::system {

namespace {

std::optional<Mount> parse_line(std::string_view line) {
    std::vector<std::string_view> fields;
    for (const auto field : std::views::split(line, ' ')) {
        if (!field.empty() && fields.size() < 3) {
            fields.emplace_back(field.begin(), field.end());
        }
    }
    if (fields.size() < 3) {
        return std::nullopt;
    }
    return Mount{
        .device = unescape(fields[0]), .mount = unescape(fields[1]), .fs = std::string(fields[2])};
}

} // namespace

std::string unescape(std::string_view field) {
    std::string out;
    out.reserve(field.size());
    while (!field.empty()) {
        unsigned code = 0;
        const bool escaped =
            field.size() >= 4 && field.front() == '\\' &&
            std::from_chars(field.data() + 1, field.data() + 4, code, 8).ptr == field.data() + 4 &&
            code <= 0xFF;
        out += escaped ? static_cast<char>(code) : field.front();
        field.remove_prefix(escaped ? 4 : 1);
    }
    return out;
}

std::vector<Mount> mounts(std::string_view table) {
    std::vector<Mount> found;
    for (const auto line : std::views::split(table, '\n')) {
        const auto mount = parse_line(std::string_view(line.begin(), line.end()));
        if (!mount || !mount->device.starts_with("/dev/") ||
            mount->device.starts_with("/dev/loop")) {
            continue;
        }
        const auto same = std::ranges::find(found, mount->device, &Mount::device);
        if (same == found.end()) {
            found.push_back(*mount);
        } else if (mount->mount.size() < same->mount.size()) {
            *same = *mount;
        }
    }
    std::ranges::sort(found, {}, &Mount::mount);
    return found;
}

std::optional<Disk> sizes(const Mount& mount) {
    struct statvfs stat{};
    if (::statvfs(mount.mount.c_str(), &stat) != 0) {
        return std::nullopt;
    }
    const std::uint64_t block = stat.f_frsize;
    const std::uint64_t blocks = stat.f_blocks;
    const std::uint64_t free = stat.f_bfree;
    return Disk{.mount = mount.mount,
                .device = mount.device,
                .fs = mount.fs,
                .total = blocks * block,
                .used = (blocks > free ? blocks - free : 0) * block,
                .available = static_cast<std::uint64_t>(stat.f_bavail) * block};
}

} // namespace lunebar::services::system
