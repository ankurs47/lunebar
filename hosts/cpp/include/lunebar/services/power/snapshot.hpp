#pragma once

#include "lunebar/services/setter.hpp"
#include "lunebar/services/source.hpp"

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lunebar::services::power {

/// The profiles power-profiles-daemon knows, from saver to performance.
inline constexpr std::array<std::string_view, 3> kKnownProfiles{"power-saver", "balanced",
                                                                "performance"};

/// The system actions logind lets the user take, asked when the feed starts.
struct Can {
    bool suspend = false;
    bool hibernate = false;
    bool reboot = false;
    bool power_off = false;

    [[nodiscard]] bool operator==(const Can&) const = default;
};

/// A session or system action, through logind.
enum class Action : unsigned char { Lock, Suspend, Hibernate, Reboot, PowerOff };

/// What the daemons last told the backend. The fields are kept while stopped: a feed that stops
/// keeps its values.
struct Snapshot {
    /// logind owns its name on the system bus.
    bool logind = false;
    /// None without power-profiles-daemon.
    std::optional<std::string> profile;
    /// Saver to performance; empty without the daemon.
    std::vector<std::string> profiles;
    /// Why performance is held back, if it is.
    std::optional<std::string> degraded;
    Can can;
    /// The session is kept from idling (an idle inhibitor is held, or about to be).
    bool stay_awake = false;

    [[nodiscard]] bool operator==(const Snapshot&) const = default;
};

/// Follows power-profiles-daemon and logind's permissions while its `Follow` holds. logind's
/// presence is always followed.
class Backend : public Source<Snapshot, bool> {
public:
    /// Asks for `profile`, the write ending once the daemon has answered.
    [[nodiscard]] virtual Write set_profile(std::string profile) = 0;
    /// Holds or releases the idle inhibitor, whether followed or not.
    virtual void stay_awake(bool on) = 0;
    [[nodiscard]] virtual Write act(Action action) = 0;
};

/// What keeps the session from idling: the Wayland idle inhibitor for the bar, a fake in tests.
class StayAwake {
public:
    virtual ~StayAwake() = default;

    /// Whether the session is to be kept awake (`set(true)` and the holder is there).
    [[nodiscard]] virtual bool wanted() const = 0;
    /// Holds the session awake, or lets it idle.
    virtual void set(bool on) = 0;
};

/// A backend for tests and `lunebar --test`: a profile asked for and staying awake are applied, as
/// the daemon and compositor would confirm them; an action is recorded and succeeds. Its requests
/// are the profiles asked for, the actions taken by name (`power_off`), and `stay_awake on` or
/// `off`.
class FakeBackend final : public FakeSource<Backend, Snapshot, bool, std::string> {
public:
    [[nodiscard]] static std::string_view name_of(Action action) noexcept;

    Write set_profile(std::string profile) override;
    void stay_awake(bool on) override;
    Write act(Action action) override;
};

} // namespace lunebar::services::power
