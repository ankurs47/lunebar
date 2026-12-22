#pragma once

#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/core/thread_pool.hpp"

#include <filesystem>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>

namespace lunebar::core {

/// Where `bar.secret` looks first (libsecret in the bar, a fake in tests).
class Keyring {
public:
    virtual ~Keyring() = default;

    /// `name`'s secret, nothing when it has none. Throws `Error` when the keyring cannot be asked.
    [[nodiscard]] virtual Task<std::optional<std::string>> lookup(std::string name,
                                                                  std::stop_token stop) = 0;
};

/// A name is one path component: no folders, no `..`. Throws `Error::failed` otherwise.
void check_secret_name(std::string_view name);

/// The text of the file `dir/secrets/name` without its last line break, nothing when there is no
/// file. Only its owner may read it: a file others can read is refused, without its value.
/// Blocks: run it on the thread pool. Throws `Error::failed`.
[[nodiscard]] std::optional<std::string> read_secret_file(const std::filesystem::path& dir,
                                                          const std::string& name);

/// `name`'s secret from `keyring` (when there is one) or `dir/secrets/name`; nothing when neither
/// has it. A keyring that failed, with no file to fall back on, is an error: the secret may be
/// there. A secret's value is never logged or put in an error.
[[nodiscard]] Task<std::optional<std::string>>
lookup_secret(Keyring* keyring, ThreadPool& pool, Scheduler& scheduler, std::filesystem::path dir,
              std::string name, std::stop_token stop);

} // namespace lunebar::core
