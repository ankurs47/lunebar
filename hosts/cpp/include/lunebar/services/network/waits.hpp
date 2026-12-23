#pragma once

#include "lunebar/core/primitives.hpp"
#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/services/network/model.hpp"

#include <chrono>
#include <cstdint>
#include <expected>
#include <map>
#include <memory>
#include <optional>
#include <string>

namespace lunebar::services::network {

/// What a request whose outcome comes later waits for.
struct Until {
    enum class Kind : unsigned char {
        /// The active connection at `path` is activated; `seen` once it was listed.
        Activated,
        /// A Wi-Fi device's `LastScan` passed `before`.
        Scanned,
    };

    Kind kind = Kind::Activated;
    std::string path;
    bool seen = false;
    std::int64_t before = -1;

    [[nodiscard]] static Until activated(std::string path) {
        Until until;
        until.kind = Kind::Activated;
        until.path = std::move(path);
        return until;
    }
    [[nodiscard]] static Until scanned(std::int64_t before) {
        Until until;
        until.kind = Kind::Scanned;
        until.before = before;
        return until;
    }
};

/// The latest `LastScan` of the Wi-Fi devices (milliseconds since boot), or -1.
[[nodiscard]] std::int64_t last_scan(const Model& model);

/// How the wait ends if the model settles it: the error's reason, or success.
[[nodiscard]] std::optional<std::expected<void, std::string>> outcome(Until& until,
                                                                      const Model& model);

/// Requests whose outcome comes later: an activation waits for its active connection to finish
/// activating or fail (60 s), and a scan waits for a device's `LastScan` to move (15 s, then its
/// results are what they are). Every refresh checks the waits against the new model.
class Waits {
public:
    static constexpr std::chrono::milliseconds kActivatedWithin{60'000};
    static constexpr std::chrono::milliseconds kScannedWithin{15'000};

    explicit Waits(core::Scheduler& scheduler) : scheduler_(scheduler) {}
    ~Waits();
    Waits(const Waits&) = delete;
    Waits& operator=(const Waits&) = delete;

    /// Ends when `until` holds (at once if `model` already settles it), or as its timeout says;
    /// fails with the reason it gives.
    [[nodiscard]] core::Task<void> until(Until what, const Model& model);

    /// Ends the waits the model settles.
    void check(const Model& model);

    /// Fails every wait with `reason`.
    void fail_all(const std::string& reason);

    [[nodiscard]] std::size_t pending() const noexcept { return waits_->size(); }

private:
    struct Wait {
        Until until;
        std::shared_ptr<core::ReadyGate> gate;
    };
    using List = std::map<std::uint64_t, Wait>;

    /// Takes a wait's entry out of the list when it is destroyed. A parameter of the wait's
    /// coroutine, so it goes with the frame even if the task is dropped before it ever ran.
    struct Forget {
        std::weak_ptr<List> list;
        std::uint64_t id;

        Forget(std::weak_ptr<List> from, std::uint64_t entry) : list(std::move(from)), id(entry) {}
        Forget(Forget&&) noexcept = default;
        Forget& operator=(Forget&&) = delete;
        ~Forget();
    };

    // Lazy and eager parts apart: the list entry is made when `until` is called, not on first poll.
    static core::Task<void> wait_for(core::Scheduler* scheduler, Forget forget,
                                     std::shared_ptr<core::ReadyGate> gate, Until::Kind kind);
    static core::Task<void> settled(std::expected<void, std::string> result);

    core::Scheduler& scheduler_;
    std::shared_ptr<List> waits_ = std::make_shared<List>();
    std::uint64_t next_ = 0;
};

} // namespace lunebar::services::network
