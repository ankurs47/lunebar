#include "lunebar/services/network/waits.hpp"

#include "lunebar/core/error.hpp"

#include <algorithm>

namespace lunebar::services::network {

namespace {

// NMActiveConnectionState.
constexpr std::uint32_t kActivated = 2;
constexpr std::uint32_t kDeactivated = 4;

using Result = std::expected<void, std::string>;

Result couldnt_connect() {
    return std::unexpected("couldn't connect");
}

std::optional<Result> activation_outcome(Until& until, const Model& model) {
    const auto found = model.active.find(until.path);
    const auto state = found == model.active.end()
                           ? std::nullopt
                           : platform::dbus::property_as<std::uint32_t>(found->second, "State");
    if (state == kActivated) {
        return Result();
    }
    if (state == kDeactivated) {
        return couldnt_connect();
    }
    if (state) {
        until.seen = true;
        return std::nullopt;
    }
    return until.seen ? std::optional(couldnt_connect()) : std::nullopt;
}

} // namespace

std::int64_t last_scan(const Model& model) {
    std::int64_t latest = -1;
    for (const auto& [path, wireless] : model.wireless) {
        if (const auto scanned = platform::dbus::property_as<std::int64_t>(wireless, "LastScan")) {
            latest = std::max(latest, *scanned);
        }
    }
    return latest;
}

std::optional<Result> outcome(Until& until, const Model& model) {
    if (until.kind == Until::Kind::Activated) {
        return activation_outcome(until, model);
    }
    return last_scan(model) > until.before ? std::optional(Result()) : std::nullopt;
}

Waits::~Waits() {
    fail_all("stopped");
}

core::Task<void> Waits::settled(Result result) {
    if (!result) {
        throw core::Error::failed(result.error());
    }
    co_return;
}

core::Task<void> Waits::until(Until what, const Model& model) {
    if (const auto done = outcome(what, model)) {
        return settled(*done);
    }
    const auto id = ++next_;
    const auto gate = std::make_shared<core::ReadyGate>();
    const auto kind = what.kind;
    waits_->emplace(id, Wait{.until = std::move(what), .gate = gate});
    return wait_for(&scheduler_, waits_, id, gate, kind);
}

core::Task<void> Waits::wait_for(core::Scheduler* scheduler, std::weak_ptr<List> list,
                                 std::uint64_t id, std::shared_ptr<core::ReadyGate> gate,
                                 Until::Kind kind) {
    // However the wait ends, its entry goes with it.
    struct Forget {
        std::weak_ptr<List> list;
        std::uint64_t id;
        ~Forget() {
            if (const auto found = list.lock()) {
                found->erase(id);
            }
        }
    } const forget{std::move(list), id};
    const auto within = kind == Until::Kind::Activated ? kActivatedWithin : kScannedWithin;
    try {
        co_await gate->wait(*scheduler, within, {});
    } catch (const core::Error& error) {
        if (error.kind() != core::ErrorKind::TimedOut) {
            throw;
        }
        // A scan that outlasts its limit has the results it has.
        if (kind == Until::Kind::Activated) {
            throw core::Error::failed("timed out");
        }
    }
}

void Waits::check(const Model& model) {
    // Settled first and ended after: ending one may start another wait.
    std::vector<std::pair<std::shared_ptr<core::ReadyGate>, Result>> done;
    for (auto& [id, wait] : *waits_) {
        if (auto result = outcome(wait.until, model)) {
            done.emplace_back(wait.gate, std::move(*result));
        }
    }
    for (const auto& [gate, result] : done) {
        if (result) {
            gate->mark_ready();
        } else {
            gate->mark_failed(core::Error::failed(result.error()));
        }
    }
}

void Waits::fail_all(const std::string& reason) {
    const auto pending = *waits_;
    for (const auto& [id, wait] : pending) {
        wait.gate->mark_failed(core::Error::failed(reason));
    }
}

} // namespace lunebar::services::network
