#pragma once

#include "lunebar/contract/value.hpp"

#include <array>
#include <bitset>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lunebar::services {

/// One capability, named after the feature, not the protocol (`docs/design/capabilities.md`).
enum class Cap : std::uint8_t {
    Workspaces,
    Windows,
    WindowWorkspaces,
    MoveWindows,
    Urgent,
    Fullscreen,
    Columns,
    KeyboardLayout,
    Modes,
    Overview,
    PowerOffMonitors,
    Quit,
    Blur,
    PopupKeys,
    EntryKeys,
    WindowCapture,
    StayAwake,
};

inline constexpr std::array kAllCaps = {
    Cap::Workspaces, Cap::Windows,    Cap::WindowWorkspaces, Cap::MoveWindows,
    Cap::Urgent,     Cap::Fullscreen, Cap::Columns,          Cap::KeyboardLayout,
    Cap::Modes,      Cap::Overview,   Cap::PowerOffMonitors, Cap::Quit,
    Cap::Blur,       Cap::PopupKeys,  Cap::EntryKeys,        Cap::WindowCapture,
    Cap::StayAwake,
};

/// The name `bar.caps` uses.
[[nodiscard]] std::string_view name_of(Cap cap) noexcept;
[[nodiscard]] std::optional<Cap> cap_named(std::string_view name) noexcept;

/// What the running backend can provide, fixed once it has started, and handed to JS as
/// `bar.caps`. Nothing holds until a backend says so.
class Caps {
public:
    Caps() = default;
    Caps(std::initializer_list<Cap> caps) {
        for (const Cap cap : caps) {
            bits_.set(index(cap));
        }
    }

    [[nodiscard]] bool has(Cap cap) const noexcept { return bits_.test(index(cap)); }
    [[nodiscard]] Caps united_with(const Caps& other) const noexcept {
        Caps copy = *this;
        copy.bits_ |= other.bits_;
        return copy;
    }
    /// The capabilities not in the set, in the table's order.
    [[nodiscard]] std::vector<Cap> missing() const;
    /// The set with `LUNEBAR_CAPS` applied: a comma-separated list of `-name`, each turning a
    /// capability off. It can only remove; anything else is a problem, returned to be logged.
    struct Restricted;
    [[nodiscard]] Restricted restricted_by(std::string_view spec) const;
    [[nodiscard]] Caps with(Cap cap) const noexcept {
        Caps copy = *this;
        copy.bits_.set(index(cap));
        return copy;
    }
    [[nodiscard]] Caps without(Cap cap) const noexcept {
        Caps copy = *this;
        copy.bits_.reset(index(cap));
        return copy;
    }

    /// Every capability by name, `true` or `false`: what `bar.caps` is made from.
    [[nodiscard]] contract::Value to_value() const;

    [[nodiscard]] bool operator==(const Caps&) const = default;

private:
    [[nodiscard]] static constexpr std::size_t index(Cap cap) noexcept {
        return static_cast<std::size_t>(cap);
    }

    std::bitset<kAllCaps.size()> bits_;
};

struct Caps::Restricted {
    Caps caps;
    std::vector<std::string> problems;
};

} // namespace lunebar::services
