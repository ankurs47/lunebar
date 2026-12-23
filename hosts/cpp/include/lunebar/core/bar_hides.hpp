#pragma once

// `lunebar msg bar show|hide|toggle`: which bar windows the user hid.

#include <expected>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace lunebar::core {

enum class HideAction : unsigned char { Show, Hide, Toggle };

/// `show`, `hide` or `toggle`; the usage when it is none of them.
[[nodiscard]] std::expected<HideAction, std::string>
parse_hide_action(std::optional<std::string_view> word);

/// A window a command can reach: its key, the bar's name and the output it is on.
struct HideTarget {
    std::string key;
    std::string name;
    std::string output;
};

class BarHides {
public:
    /// Applies `action` to the windows named `name` (every one without a name) on `output` (every
    /// one without an output); the reason when nothing matches a given name or output. Toggling
    /// hides all of them while any shows.
    [[nodiscard]] std::expected<void, std::string> apply(HideAction action,
                                                         const std::vector<HideTarget>& bars,
                                                         std::optional<std::string_view> name,
                                                         std::optional<std::string_view> output);

    [[nodiscard]] bool contains(const std::string& key) const { return keys_.contains(key); }
    [[nodiscard]] const std::set<std::string>& keys() const noexcept { return keys_; }

private:
    std::set<std::string> keys_;
};

} // namespace lunebar::core
