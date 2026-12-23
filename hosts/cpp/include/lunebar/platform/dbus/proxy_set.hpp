#pragma once

#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/platform/dbus/bus.hpp"
#include "lunebar/platform/dbus/watched_proxy.hpp"

#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>

namespace lunebar::platform::dbus {

/// Proxies for one interface of a daemon's objects, kept to the paths wanted: `sync` makes those
/// missing and drops the rest. Each is a `WatchedProxy` told to call `on_change`.
class ProxySet : public std::enable_shared_from_this<ProxySet> {
public:
    using Changed = std::function<void()>;
    /// Sees each proxy made, before `on_change`, and returns it with the handlers it wants added.
    using Hook = std::function<WatchedProxy(const std::string& path, WatchedProxy proxy)>;

    /// `on_change()` after each new proxy, each that could not be made, and each change to one.
    [[nodiscard]] static std::shared_ptr<ProxySet> make(core::Scheduler& scheduler, Bus bus,
                                                        std::string name, std::string iface,
                                                        Changed on_change, Hook on_new = {});
    ~ProxySet();

    ProxySet(const ProxySet&) = delete;
    ProxySet& operator=(const ProxySet&) = delete;

    /// Follows the objects in `wanted`, and only those.
    void sync(const std::set<std::string>& wanted);
    /// Drops every proxy, and those still being made.
    void clear();

    /// No proxy is still being made.
    [[nodiscard]] bool settled() const noexcept { return making_.empty(); }
    [[nodiscard]] Proxy get(const std::string& path) const;
    [[nodiscard]] std::set<std::string> paths() const;

private:
    ProxySet(core::Scheduler& scheduler, Bus bus, std::string name, std::string iface,
             Changed on_change, Hook on_new)
        : scheduler_(scheduler), bus_(std::move(bus)), name_(std::move(name)),
          iface_(std::move(iface)), on_change_(std::move(on_change)), on_new_(std::move(on_new)) {}

    void make_missing(const std::set<std::string>& wanted);
    void drop_unwanted(const std::set<std::string>& wanted);
    void finish(const std::string& path, Proxy proxy);
    /// Stops and frees a scope later: it may be the one running the caller.
    void retire(std::unique_ptr<core::TaskScope> scope);

    static core::Task<void> make_one(std::stop_token stop, std::weak_ptr<ProxySet> weak,
                                     core::Scheduler* scheduler, Bus bus, Object at);

    core::Scheduler& scheduler_;
    Bus bus_;
    std::string name_;
    std::string iface_;
    Changed on_change_;
    Hook on_new_;
    std::map<std::string, WatchedProxy> proxies_;
    std::map<std::string, std::unique_ptr<core::TaskScope>> making_;
};

} // namespace lunebar::platform::dbus
