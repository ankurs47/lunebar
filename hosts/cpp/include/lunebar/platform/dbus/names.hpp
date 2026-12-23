#pragma once

#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/platform/dbus/bus.hpp"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace lunebar::platform::dbus {

/// Reports a bus name's owner, as its unique name: first when known, then at each change; none
/// when it has none. Stops when dropped, and nothing is reported after.
class NameWatch {
public:
    using Report = std::function<void(std::optional<std::string_view> owner)>;

    /// A watch that reports nothing: the bus could not be reached.
    NameWatch() = default;
    NameWatch(const Connection& connection, std::string_view name, Report report);
    ~NameWatch();

    NameWatch(NameWatch&&) noexcept;
    NameWatch& operator=(NameWatch&&) noexcept;
    NameWatch(const NameWatch&) = delete;
    NameWatch& operator=(const NameWatch&) = delete;

    /// Watches once `bus` is connected; a bus that cannot be reached reports no owner, once.
    [[nodiscard]] static NameWatch on_bus(core::Scheduler& scheduler, const Bus& bus,
                                          std::string name, Report report);

    /// What the watch has made, shared with the connecting that may still be going on.
    struct Watching;

private:
    void stop() noexcept;

    std::shared_ptr<Watching> watching_;
    /// Only while connecting; a scope cannot move, so it sits behind a pointer.
    std::unique_ptr<core::TaskScope> connecting_;
};

/// Reports the bus names under a namespace (`org.mpris.MediaPlayer2` and
/// `org.mpris.MediaPlayer2.*`): first each one there is, once the bus has listed them (then
/// `listed`), and then each that appears, goes or changes hands. Stops when dropped, and nothing is
/// reported after.
class NamespaceWatch {
public:
    /// `had_owner` and `has_owner` say what happened: a name that appears has none before, one that
    /// goes has none after, and one that changes hands has both.
    using Changed = std::function<void(std::string_view name, bool had_owner, bool has_owner)>;

    NamespaceWatch(core::Scheduler& scheduler, Connection connection, std::string prefix,
                   Changed changed, std::function<void()> listed);
    ~NamespaceWatch();

    NamespaceWatch(const NamespaceWatch&) = delete;
    NamespaceWatch& operator=(const NamespaceWatch&) = delete;
    NamespaceWatch(NamespaceWatch&&) = delete;
    NamespaceWatch& operator=(NamespaceWatch&&) = delete;

private:
    struct State;

    static core::Task<void> list(std::stop_token stop, std::weak_ptr<State> weak,
                                 core::Scheduler* scheduler, Connection connection);

    Connection connection_;
    std::shared_ptr<State> state_;
    unsigned subscription_ = 0;
    core::TaskScope listing_;
};

/// Holds a bus name until dropped; `held` is told whether it is ours (`false` while another
/// connection has it, and `true` once that one lets go).
class NameOwner {
public:
    NameOwner(const Connection& connection, std::string_view name, std::function<void(bool)> held);
    ~NameOwner();

    NameOwner(NameOwner&& other) noexcept;
    NameOwner& operator=(NameOwner&& other) noexcept;
    NameOwner(const NameOwner&) = delete;
    NameOwner& operator=(const NameOwner&) = delete;

private:
    unsigned id_ = 0;
};

} // namespace lunebar::platform::dbus
