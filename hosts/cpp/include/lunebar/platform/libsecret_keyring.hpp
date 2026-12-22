#pragma once

#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/secrets.hpp"

#include <chrono>

namespace lunebar::platform {

/// The session's Secret Service, through libsecret: items with the attributes
/// `{ application: 'lunebar', name }`, matched by attributes alone, so
/// `secret-tool store application lunebar name <name>` works too.
class LibsecretKeyring final : public core::Keyring {
public:
    /// Long enough to type a password into the keyring's unlock prompt.
    static constexpr std::chrono::seconds kLookupTimeout{120};

    explicit LibsecretKeyring(core::Scheduler& scheduler) noexcept : scheduler_(scheduler) {}

    [[nodiscard]] core::Task<std::optional<std::string>> lookup(std::string name,
                                                                std::stop_token stop) override;

private:
    core::Scheduler& scheduler_;
};

} // namespace lunebar::platform
