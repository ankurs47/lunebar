#include "lunebar/core/secrets.hpp"

#include "lunebar/core/error.hpp"
#include "lunebar/core/log.hpp"

#include <format>

namespace lunebar::core {

void check_secret_name(std::string_view name) {
    const bool plain = !name.empty() && name != "." && name != ".." &&
                       name.find_first_of(std::string_view("/\0", 2)) == std::string_view::npos;
    if (!plain) {
        throw Error::failed(std::format("secret: bad name \"{}\"", name));
    }
}

Task<std::optional<std::string>> lookup_secret(Keyring* keyring, SecretFiles& files,
                                               ThreadPool& pool, Scheduler& scheduler,
                                               std::filesystem::path dir, std::string name,
                                               std::stop_token stop) {
    check_secret_name(name);
    std::optional<std::string> keyring_error;
    if (keyring != nullptr) {
        try {
            if (auto secret = co_await keyring->lookup(name, stop)) {
                co_return secret;
            }
        } catch (const Error& error) {
            if (error.kind() == ErrorKind::Cancelled) {
                throw;
            }
            log_debug("secret", "keyring: {}; trying the file", error.what());
            keyring_error = error.what();
        }
    }
    auto found =
        co_await pool.run(scheduler, std::move(stop),
                          [&files, path = dir / "secrets" / name] { return files.read(path); });
    if (!found && keyring_error) {
        throw Error::failed(std::format("secret: {}", *keyring_error));
    }
    if (found) {
        found->erase(found->find_last_not_of("\r\n") + 1);
    }
    co_return found;
}

} // namespace lunebar::core
