#include "lunebar/core/secrets.hpp"

#include "lunebar/core/error.hpp"
#include "lunebar/core/log.hpp"

#include <cerrno>
#include <cstring>
#include <format>
#include <fstream>
#include <iterator>
#include <system_error>

namespace lunebar::core {

void check_secret_name(std::string_view name) {
    const bool plain = !name.empty() && name != "." && name != ".." &&
                       name.find_first_of(std::string_view("/\0", 2)) == std::string_view::npos;
    if (!plain) {
        throw Error::failed(std::format("secret: bad name \"{}\"", name));
    }
}

std::optional<std::string> read_secret_file(const std::filesystem::path& dir,
                                            const std::string& name) {
    const auto path = dir / "secrets" / name;
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        if (errno == ENOENT) {
            return std::nullopt;
        }
        throw Error::failed(std::format("secret: {}: {}", path.string(), std::strerror(errno)));
    }
    std::error_code error;
    const auto status = std::filesystem::status(path, error);
    if (error) {
        throw Error::failed(std::format("secret: {}: {}", path.string(), error.message()));
    }
    const auto mode = static_cast<unsigned>(status.permissions()) & 0777U;
    if ((mode & 077U) != 0) {
        throw Error::failed(std::format(
            "secret: {} is readable by others (mode {:o}); chmod 600 it", path.string(), mode));
    }
    std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    if (file.bad()) {
        throw Error::failed(std::format("secret: {}: {}", path.string(), std::strerror(errno)));
    }
    text.erase(text.find_last_not_of("\r\n") + 1);
    return text;
}

Task<std::optional<std::string>> lookup_secret(Keyring* keyring, ThreadPool& pool,
                                               Scheduler& scheduler, std::filesystem::path dir,
                                               std::string name, std::stop_token stop) {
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
    auto found = co_await pool.run(
        scheduler, std::move(stop),
        [dir = std::move(dir), name = std::move(name)] { return read_secret_file(dir, name); });
    if (!found && keyring_error) {
        throw Error::failed(std::format("secret: {}", *keyring_error));
    }
    co_return found;
}

} // namespace lunebar::core
