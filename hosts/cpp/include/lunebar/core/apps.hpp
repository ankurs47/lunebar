#pragma once

#include "lunebar/core/primitives.hpp"
#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/core/thread_pool.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lunebar::core {

/// What Lunebar uses of a desktop entry, as plain data.
struct AppEntry {
    /// The desktop id without `.desktop`: `org.mozilla.firefox`.
    std::string id;
    std::string name;
    /// A theme icon name or an absolute path.
    std::optional<std::string> icon;
    std::optional<std::string> wm_class;
    /// Desktop actions as `(id, name)`.
    std::vector<std::pair<std::string, std::string>> actions;

    bool operator==(const AppEntry&) const = default;
};

/// The entry for `app_id`, first found of: the exact desktop id, the id in any case,
/// `StartupWMClass`, and the last dotted part of each (`org.wezfurlong.wezterm` and `wezterm`).
/// Nothing for an empty id. The pointer is into `entries`.
[[nodiscard]] const AppEntry* find_app(const std::vector<AppEntry>& entries,
                                       std::string_view app_id);

/// Where the installed apps are read from (GIO in the bar, a fake in tests).
class AppSource {
public:
    virtual ~AppSource() = default;

    /// Every app that shows in menus. Blocks: it runs on the thread pool.
    [[nodiscard]] virtual std::vector<AppEntry> read() = 0;
};

/// Starts apps (GIO in the bar, a fake in tests).
class AppLauncher {
public:
    virtual ~AppLauncher() = default;

    /// Starts the app `id`, or its desktop action `action`. Throws `Error::failed` when there is
    /// no such app or action, or it does not start.
    virtual void launch(std::string_view id, std::optional<std::string_view> action) = 0;
};

/// The installed apps by `app_id`, read on the thread pool at first use and again after
/// `changed()`. A read goes on whether or not anyone still waits for it.
///
/// A read already running on a worker cannot be interrupted, and it uses the source: the read
/// holds its own share of it, so the index can go first.
class AppIndex {
public:
    AppIndex(std::shared_ptr<AppSource> source, ThreadPool& pool, Scheduler& scheduler)
        : source_(std::move(source)), pool_(pool), scheduler_(scheduler) {}

    AppIndex(const AppIndex&) = delete;
    AppIndex& operator=(const AppIndex&) = delete;

    /// `entries` in place of the installed apps, for tests of what sits above this.
    void fake(std::vector<AppEntry> entries);

    /// The entry for `app_id` if the apps have been read (an inner nothing: no such app); else
    /// starts reading them and answers nothing.
    [[nodiscard]] std::optional<std::optional<AppEntry>> lookup_now(std::string_view app_id);

    /// The entry for `app_id`, reading the apps first if they have not been. Throws `Error` when
    /// `stop` is requested or the read fails.
    [[nodiscard]] Task<std::optional<AppEntry>> lookup(std::string app_id, std::stop_token stop);

    /// The apps changed: the next lookup reads them again; a read under way starts over.
    void changed();

    /// Whether a read is under way.
    [[nodiscard]] bool reading() const noexcept { return state_ == State::Reading; }

private:
    enum class State : std::uint8_t { Unread, Reading, Read };

    [[nodiscard]] Task<void> read();

    std::shared_ptr<AppSource> source_;
    ThreadPool& pool_;
    Scheduler& scheduler_;
    State state_ = State::Unread;
    bool dirty_ = false;
    std::uint64_t generation_ = 0; // bumped by `fake`, which a read under way must not undo
    std::vector<AppEntry> entries_;
    ReadyGate gate_;
    TaskScope scope_; // last: stopped first, before what the read uses goes
};

} // namespace lunebar::core
