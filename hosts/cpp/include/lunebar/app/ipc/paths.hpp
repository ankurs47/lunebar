#pragma once

#include "lunebar/core/environment.hpp"

#include <expected>
#include <filesystem>
#include <string>
#include <system_error>

namespace lunebar::app::ipc {

/// Where a bar listens, and the lock that says a bar is running there: one pair per display.
struct Paths {
    std::filesystem::path socket;
    std::filesystem::path lock;

    /// `$LUNEBAR_SOCKET`, else `$XDG_RUNTIME_DIR/lunebar/<display>.sock`; the lock beside it. The
    /// reason when neither can be told.
    [[nodiscard]] static std::expected<Paths, std::string> resolve(const core::Environment& env);

    /// Makes the socket's folder, for its owner alone.
    [[nodiscard]] std::error_code create_dir() const;

    [[nodiscard]] bool operator==(const Paths&) const = default;
};

} // namespace lunebar::app::ipc
