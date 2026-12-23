#pragma once

#include "lunebar/core/error.hpp"
#include "lunebar/core/secrets.hpp"

#include <map>
#include <optional>
#include <string>

namespace lunebar::testing {

/// A `core::SecretFiles` with the files a test gives it, by path.
class FakeSecretFiles final : public core::SecretFiles {
public:
    void set(const std::filesystem::path& path, std::string text) {
        files_[path] = std::move(text);
    }
    /// Reading `path` fails with `why`, as a file others can read does.
    void refuse(const std::filesystem::path& path, std::string why) {
        refused_[path] = std::move(why);
    }

    [[nodiscard]] std::optional<std::string> read(const std::filesystem::path& path) override {
        if (const auto refused = refused_.find(path); refused != refused_.end()) {
            throw core::Error::failed(refused->second);
        }
        const auto found = files_.find(path);
        return found == files_.end() ? std::nullopt : std::optional(found->second);
    }

private:
    std::map<std::filesystem::path, std::string> files_;
    std::map<std::filesystem::path, std::string> refused_;
};

} // namespace lunebar::testing
