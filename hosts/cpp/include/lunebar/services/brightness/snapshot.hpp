#pragma once

#include "lunebar/services/setter.hpp"
#include "lunebar/services/source.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lunebar::services::brightness {

enum class Kind : unsigned char { Backlight, Ddc };

[[nodiscard]] constexpr std::string_view name_of(Kind kind) noexcept {
    return kind == Kind::Ddc ? "ddc" : "backlight";
}

struct Display {
    /// `backlight:<name>` or `ddc:<bus>`.
    std::string id;
    std::string name;
    Kind kind = Kind::Backlight;
    /// 0-100; none until a monitor's first read.
    std::optional<std::uint32_t> level;
    /// The connector it shows on, when known.
    std::optional<std::string> output;

    [[nodiscard]] bool operator==(const Display&) const = default;
};

/// Backlights first, then monitors by bus.
struct Snapshot {
    std::vector<Display> displays;

    [[nodiscard]] bool operator==(const Snapshot&) const = default;
};

/// What to follow: the levels at all, and DDC/CI at the fast rate (a held `live`).
struct Follow {
    bool levels = false;
    bool live = false;

    [[nodiscard]] bool operator==(const Follow&) const = default;
};

class Backend : public Source<Snapshot, Follow> {
public:
    /// Sets display `id` to `level` (0-100), the write ending once it is applied or refused.
    [[nodiscard]] virtual Write set_level(const std::string& id, std::uint32_t level) = 0;
    /// Whether to look for DDC/CI monitors (`services.brightness.ddc`).
    virtual void use_ddc(bool on) = 0;
};

/// A backend for tests and `lunebar --test`: a level asked for is applied, as the hardware would
/// confirm it. Its requests are `(id, level)` pairs, and `("ddc", 0 or 1)` for `use_ddc`.
class FakeBackend final
    : public FakeSource<Backend, Snapshot, Follow, std::pair<std::string, std::uint32_t>> {
public:
    Write set_level(const std::string& id, std::uint32_t level) override;
    void use_ddc(bool on) override;
};

} // namespace lunebar::services::brightness
