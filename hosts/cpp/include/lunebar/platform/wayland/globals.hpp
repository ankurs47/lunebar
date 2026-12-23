#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace lunebar::platform::wayland {

/// A global the compositor announced: its registry name, interface and version.
struct Global {
    std::uint32_t name = 0;
    std::string interface;
    std::uint32_t version = 0;

    [[nodiscard]] bool operator==(const Global&) const = default;
};

/// What the compositor announced in the first round trip (`docs/design/capabilities.md`,
/// "Static"). Later globals are ignored until the next restart.
class Globals {
public:
    Globals() = default;
    explicit Globals(std::vector<Global> all) : all_(std::move(all)) {}

    [[nodiscard]] const Global* find(std::string_view interface) const;
    [[nodiscard]] bool has(std::string_view interface) const { return find(interface) != nullptr; }
    [[nodiscard]] const std::vector<Global>& all() const noexcept { return all_; }

private:
    std::vector<Global> all_;
};

} // namespace lunebar::platform::wayland
