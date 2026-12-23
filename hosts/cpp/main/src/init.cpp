#include "init.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <fstream>
#include <ostream>
#include <string_view>
#include <system_error>

namespace lunebar::app {

namespace {

// A name in the config folder, and the embedded file it is written from.
struct InitFile {
    std::string_view name;
    std::string_view embedded;
};

constexpr std::array kStarter{
    InitFile{"init.js", "data/init/init.js"},
    InitFile{"style.css", "data/init/style.css"},
    InitFile{"jsconfig.json", "data/init/jsconfig.json"},
    InitFile{"matugen/colors.css", "data/init/matugen/colors.css"},
};

constexpr std::array kTypes{
    InitFile{"types/lunebar.d.ts", "types/lunebar.d.ts"},
    InitFile{"types/globals.d.ts", "types/globals.d.ts"},
};

std::string_view source_of(std::span<const contract::EmbeddedFile> embedded,
                           std::string_view path) {
    const auto found = std::ranges::find(embedded, path, &contract::EmbeddedFile::path);
    return found == embedded.end() ? std::string_view() : found->source;
}

std::expected<void, std::string> make_parent(const std::filesystem::path& path) {
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    if (error) {
        return std::unexpected(std::format("{}: {}", path.string(), error.message()));
    }
    return {};
}

// `kept` when the file is already there: the user's own is never overwritten.
std::expected<InitOutcome, std::string> create(const std::filesystem::path& path,
                                               std::string_view text) {
    if (const auto parent = make_parent(path); !parent) {
        return std::unexpected(parent.error());
    }
    std::ofstream file(path, std::ios::binary | std::ios::noreplace);
    if (!file) {
        if (std::filesystem::exists(path)) {
            return InitOutcome::Kept;
        }
        return std::unexpected(std::format("{}: can't create it", path.string()));
    }
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    file.close();
    if (!file) {
        return std::unexpected(std::format("{}: can't write it", path.string()));
    }
    return InitOutcome::Written;
}

std::expected<void, std::string> replace(const std::filesystem::path& path, std::string_view text) {
    if (const auto parent = make_parent(path); !parent) {
        return parent;
    }
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    file.close();
    if (!file) {
        return std::unexpected(std::format("{}: can't write it", path.string()));
    }
    return {};
}

} // namespace

std::expected<std::vector<InitResult>, std::string>
write_init(const std::filesystem::path& dir, bool types_only,
           std::span<const contract::EmbeddedFile> embedded) {
    std::vector<InitResult> done;
    if (!types_only) {
        for (const auto& [name, from] : kStarter) {
            const auto path = dir / name;
            const auto outcome = create(path, source_of(embedded, from));
            if (!outcome) {
                return std::unexpected(outcome.error());
            }
            done.push_back({path, *outcome});
        }
    }
    for (const auto& [name, from] : kTypes) {
        const auto path = dir / name;
        if (const auto written = replace(path, source_of(embedded, from)); !written) {
            return std::unexpected(written.error());
        }
        done.push_back({path, InitOutcome::Written});
    }
    return done;
}

int run_init(const std::filesystem::path& dir, bool types_only,
             std::span<const contract::EmbeddedFile> embedded, std::ostream& out,
             std::ostream& err) {
    const auto done = write_init(dir, types_only, embedded);
    if (!done) {
        err << "lunebar: init: " << done.error() << '\n';
        return 1;
    }
    for (const auto& [path, outcome] : *done) {
        if (outcome == InitOutcome::Written) {
            out << "wrote " << path.string() << '\n';
        } else {
            out << "kept " << path.string() << " (it exists)\n";
        }
    }
    return 0;
}

} // namespace lunebar::app
