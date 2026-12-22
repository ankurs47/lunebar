#pragma once

#include "lunebar/core/error.hpp"
#include "lunebar/core/secrets.hpp"

#include <map>
#include <optional>
#include <string>

namespace lunebar::testing {

/// A `core::Keyring` with the secrets a test gives it, or one that fails.
class FakeKeyring final : public core::Keyring {
public:
    void set(std::string name, std::string secret) {
        secrets_[std::move(name)] = std::move(secret);
    }
    void fail(std::string why) { failure_ = std::move(why); }

    [[nodiscard]] core::Task<std::optional<std::string>> lookup(std::string name,
                                                                std::stop_token /*stop*/) override {
        if (failure_) {
            throw core::Error::failed(*failure_);
        }
        const auto found = secrets_.find(name);
        co_return found == secrets_.end() ? std::nullopt : std::optional(found->second);
    }

private:
    std::map<std::string, std::string> secrets_;
    std::optional<std::string> failure_;
};

} // namespace lunebar::testing
