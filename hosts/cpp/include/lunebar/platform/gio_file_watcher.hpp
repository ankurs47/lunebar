#pragma once

#include "lunebar/core/files.hpp"
#include "lunebar/core/scheduler.hpp"

#include <chrono>

namespace lunebar::platform {

/// `core::FileWatcher` on `Gio::FileMonitor`. A save is often several events (a write in parts, or
/// a rename over the file), so a change is reported once its events have stopped for `kSettle`.
class GioFileWatcher final : public core::FileWatcher {
public:
    /// Long enough to cover one save, short enough to feel immediate.
    static constexpr std::chrono::milliseconds kSettle{80};

    explicit GioFileWatcher(core::Scheduler& scheduler) noexcept : scheduler_(scheduler) {}

    [[nodiscard]] std::unique_ptr<core::FileWatch>
    watch(std::string path, std::move_only_function<void()> on_change) override;

private:
    core::Scheduler& scheduler_;
};

} // namespace lunebar::platform
