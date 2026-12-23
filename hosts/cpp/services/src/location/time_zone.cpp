#include "lunebar/services/location/time_zone.hpp"

#include "lunebar/core/error.hpp"
#include "lunebar/core/files.hpp"
#include "lunebar/core/log.hpp"

#include <cstdlib>
#include <system_error>

namespace lunebar::services::location {

namespace {

// `:Europe/Berlin` and `/usr/share/zoneinfo/Europe/Berlin` name `Europe/Berlin`.
std::string named(std::string_view text) {
    text.remove_prefix(text.starts_with(':') ? 1 : 0);
    constexpr std::string_view marker = "zoneinfo/";
    const auto at = text.find(marker);
    return std::string(at == std::string_view::npos ? text : text.substr(at + marker.size()));
}

std::optional<std::string> read_table(const std::filesystem::path& file) {
    try {
        return core::read_text_file(file.string());
    } catch (const core::Error& error) {
        core::log_warn("location", "can't read {}: {}", file.string(), error.what());
        return std::nullopt;
    }
}

} // namespace

Environment process_environment() {
    return [](std::string_view name) -> std::optional<std::string> {
        const auto* const value = std::getenv(std::string(name).c_str());
        return value != nullptr ? std::optional<std::string>(value) : std::nullopt;
    };
}

std::optional<std::string> local_zone(const Environment& environment,
                                      const std::filesystem::path& localtime) {
    if (const auto zone = environment("TZ"); zone && !zone->empty()) {
        return named(*zone);
    }
    std::error_code error;
    const auto target = std::filesystem::read_symlink(localtime, error);
    if (error) {
        core::log_info("location", "no system time zone: {}", error.message());
        return std::nullopt;
    }
    return named(target.string());
}

std::filesystem::path tzdata_dir(const Environment& environment) {
    const auto dir = environment("TZDIR");
    return dir && !dir->empty() ? std::filesystem::path(*dir) : "/usr/share/zoneinfo";
}

std::optional<Coordinates> city_of(const std::filesystem::path& dir, std::string_view zone) {
    const auto table = read_table(dir / "zone1970.tab");
    if (!table) {
        core::log_info("location", "no zone1970.tab in {}", dir.string());
        return std::nullopt;
    }
    if (const auto found = coordinates(*table, zone)) {
        return found;
    }
    const auto links = read_table(dir / "tzdata.zi");
    const auto target = links ? link_target(*links, zone) : std::nullopt;
    return target ? coordinates(*table, *target) : std::nullopt;
}

} // namespace lunebar::services::location
