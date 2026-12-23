#pragma once

#include "lunebar/core/secrets.hpp"

namespace lunebar::platform {

/// Reads secret files through the open descriptor, so what is checked is what is read: a file
/// swapped in after the check is not. A FIFO or device, which could block the pool, is refused
/// before it is read.
class PosixSecretFiles final : public core::SecretFiles {
public:
    [[nodiscard]] std::optional<std::string> read(const std::filesystem::path& path) override;
};

} // namespace lunebar::platform
