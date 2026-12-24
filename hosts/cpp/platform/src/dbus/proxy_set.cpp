#include "lunebar/platform/dbus/proxy_set.hpp"

#include "lunebar/core/log.hpp"

#include <algorithm>
#include <ranges>

namespace lunebar::platform::dbus {

std::shared_ptr<ProxySet> ProxySet::make(core::Scheduler& scheduler, Bus bus, std::string name,
                                         std::string iface, Changed on_change, Hook on_new) {
    return std::shared_ptr<ProxySet>(new ProxySet(scheduler, std::move(bus), std::move(name),
                                                  std::move(iface), std::move(on_change),
                                                  std::move(on_new)));
}

ProxySet::~ProxySet() {
    clear();
}

void ProxySet::retire(std::unique_ptr<core::TaskScope> scope) {
    scope->request_stop();
    scheduler_.post([scope = std::move(scope)] {});
}

void ProxySet::sync(const std::set<std::string>& wanted) {
    drop_unwanted(wanted);
    make_missing(wanted);
}

void ProxySet::drop_unwanted(const std::set<std::string>& wanted) {
    std::erase_if(proxies_, [&](const auto& entry) { return !wanted.contains(entry.first); });
    for (auto it = making_.begin(); it != making_.end();) {
        if (wanted.contains(it->first)) {
            ++it;
            continue;
        }
        retire(std::move(it->second));
        it = making_.erase(it);
    }
}

void ProxySet::make_missing(const std::set<std::string>& wanted) {
    for (const auto& path : wanted) {
        if (proxies_.contains(path) || making_.contains(path)) {
            continue;
        }
        auto scope = std::make_unique<core::TaskScope>();
        scope->spawn(make_one, weak_from_this(), &scheduler_, bus_,
                     Object{.name = name_, .path = path, .iface = iface_});
        making_.emplace(path, std::move(scope));
    }
}

core::Task<void> ProxySet::make_one(std::stop_token stop, std::weak_ptr<ProxySet> weak,
                                    core::Scheduler* scheduler, Bus bus, Object at) {
    Proxy proxy;
    try {
        proxy = co_await make_proxy(*scheduler, std::move(bus), at, stop);
    } catch (const core::Error& error) {
        if (stop.stop_requested()) {
            co_return;
        }
        core::log_debug("dbus", "no proxy for {}: {}", at.path, error.what());
    }
    if (stop.stop_requested()) {
        co_return;
    }
    if (const auto set = weak.lock()) {
        set->finish(at.path, std::move(proxy));
    }
}

void ProxySet::finish(const std::string& path, Proxy proxy) {
    if (const auto it = making_.find(path); it != making_.end()) {
        retire(std::move(it->second));
        making_.erase(it);
    }
    if (proxy) {
        auto watched = WatchedProxy(std::move(proxy)).on_properties_changed(on_change_);
        proxies_.insert_or_assign(path,
                                  on_new_ ? on_new_(path, std::move(watched)) : std::move(watched));
    }
    // A failure is a change too: whoever waits for the set to settle hears that it has.
    on_change_();
}

void ProxySet::clear() {
    proxies_.clear();
    for (auto& entry : making_) {
        retire(std::move(entry.second));
    }
    making_.clear();
}

Proxy ProxySet::get(const std::string& path) const {
    const auto it = proxies_.find(path);
    return it == proxies_.end() ? Proxy() : it->second.proxy();
}

std::set<std::string> ProxySet::paths() const {
    const auto keys = std::views::keys(proxies_);
    return {keys.begin(), keys.end()};
}

} // namespace lunebar::platform::dbus
