#pragma once

// `lunebar secret set|clear <name>`: the keyring's side of `bar.secret`, outside the bar.

#include <iosfwd>
#include <string>

namespace lunebar::app {

enum class SecretAction : unsigned char { Set, Clear };

/// Stores the secret read from `in` as `name`'s, or removes it, then asks a running bar to reload
/// so it sees the change: the exit status.
[[nodiscard]] int run_secret(SecretAction action, const std::string& name, std::istream& in,
                             std::ostream& err);

} // namespace lunebar::app
