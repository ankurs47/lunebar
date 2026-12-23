#pragma once

#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/secrets.hpp"

#include <chrono>
#include <expected>
#include <string>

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

    /// Stores `secret` as `name`'s, replacing any; for `lunebar secret set`, which runs outside
    /// the bar and so may block while the keyring unlocks. The reason it failed.
    [[nodiscard]] static std::expected<void, std::string> store(const std::string& name,
                                                                const std::string& secret);
    /// Removes `name`'s secret, if any; for `lunebar secret clear`.
    [[nodiscard]] static std::expected<void, std::string> clear(const std::string& name);

private:
    core::Scheduler& scheduler_;
};

} // namespace lunebar::platform
