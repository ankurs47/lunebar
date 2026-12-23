#pragma once

// `lunebar init`: a starter config and the types an editor checks it against.

#include "lunebar/contract/module_loader.hpp"

#include <expected>
#include <filesystem>
#include <iosfwd>
#include <span>
#include <string>
#include <vector>

namespace lunebar::app {

enum class InitOutcome : unsigned char { Written, Kept };

struct InitResult {
    std::filesystem::path path;
    InitOutcome outcome;
};

/// Writes the starter files that don't exist yet and always rewrites the types, which brings
/// them up to date after an upgrade. `types_only` leaves the starter alone. `embedded` holds
/// the files the binary carries.
[[nodiscard]] std::expected<std::vector<InitResult>, std::string>
write_init(const std::filesystem::path& dir, bool types_only,
           std::span<const contract::EmbeddedFile> embedded);

/// Prints what `write_init` did: the status, 0 when all went well.
[[nodiscard]] int run_init(const std::filesystem::path& dir, bool types_only,
                           std::span<const contract::EmbeddedFile> embedded, std::ostream& out,
                           std::ostream& err);

} // namespace lunebar::app
