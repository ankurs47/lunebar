#include "lunebar/core/log.hpp"
#include "lunebar/platform/dbus/call.hpp"
#include "lunebar/services/network/networkmanager.hpp"

namespace lunebar::services::network {

namespace dbus = platform::dbus;

namespace {

Glib::VariantContainerBase no_options() {
    return Glib::VariantContainerBase::create_tuple(
        Glib::Variant<std::map<Glib::ustring, Glib::VariantBase>>::create({}));
}

} // namespace

// A scan now and every 10 s while the networks feed runs.
void NetworkManager::follow_networks(bool on) {
    if (session_) {
        session_->scan_timer.stop();
        // The first scan goes once the Wi-Fi devices are followed (refresh), which may be later.
        session_->first_scan = on;
        if (on) {
            session_->scan_timer.start(scheduler_, kScanEvery, [weak = weak_from_this()] {
                if (const auto self = weak.lock()) {
                    self->request_scans();
                }
            });
        }
    }
    scan_if_due();
}

void NetworkManager::scan_if_due() {
    if (session_ && session_->first_scan && !kinds_.wireless->paths().empty()) {
        session_->first_scan = false;
        request_scans();
    }
}

// The networks feed's periodic scan; refusals are NetworkManager's rate limit, and ignored.
void NetworkManager::request_scans() {
    if (!session_) {
        return;
    }
    for (const auto& path : kinds_.wireless->paths()) {
        if (const auto device = kinds_.wireless->get(path)) {
            session_->scanning.spawn(&NetworkManager::ask_for_scan, &scheduler_, device);
        }
    }
}

core::Task<void> NetworkManager::ask_for_scan(std::stop_token stop, core::Scheduler* scheduler,
                                              dbus::Proxy device) {
    try {
        (void)co_await dbus::call_on(*scheduler, std::move(device), "RequestScan", no_options(),
                                     stop);
    } catch (const core::Error& error) {
        core::log_debug("network", "a scan was refused: {}", error.what());
    }
}

// A reading now, for a baseline, and each second while the rates feed runs; stopped, the counting
// starts over, so a reopened dropdown doesn't average over the time it was closed.
void NetworkManager::follow_rates(bool on) {
    if (session_) {
        session_->rates_timer.stop();
        if (session_->counting) {
            session_->counting->request_stop();
            scheduler_.post([old = std::move(session_->counting)] {});
        }
    }
    rates_.reset();
    if (on && session_) {
        count_rates();
        session_->rates_timer.start(scheduler_, kRatesEvery, [weak = weak_from_this()] {
            if (const auto self = weak.lock()) {
                self->count_rates();
            }
        });
    }
}

// One reading of the primary link's counters, on the pool; the rates change when it's back.
void NetworkManager::count_rates() {
    if (!session_) {
        return;
    }
    std::optional<std::string> device;
    for (const auto& link : snapshot_.links) {
        if (link.id == snapshot_.primary) {
            device = link.device;
        }
    }
    if (!device) {
        rates_.reset();
        set_rates(std::nullopt);
        return;
    }
    // A reading still out is let be: abandoning it each tick would starve a slow one.
    if (session_->counting) {
        return;
    }
    session_->counting = std::make_unique<core::TaskScope>();
    session_->counting->spawn(&NetworkManager::read_rates, weak_from_this(), &scheduler_, &pool_,
                              counters_, *device);
}

core::Task<void> NetworkManager::read_rates(std::stop_token stop,
                                            std::weak_ptr<NetworkManager> weak,
                                            core::Scheduler* scheduler, core::ThreadPool* pool,
                                            std::filesystem::path root, std::string device) {
    std::optional<Counters> counters;
    try {
        counters = co_await pool->run(*scheduler, stop, [root = std::move(root), device] {
            return read_counters(device, root);
        });
    } catch (const core::Error&) {
        co_return; // abandoned
    }
    if (const auto self = weak.lock(); self && !stop.stop_requested()) {
        self->counted(device, counters);
    }
}

void NetworkManager::counted(const std::string& device, const std::optional<Counters>& counters) {
    if (!session_ || !session_->counting) {
        return;
    }
    // Done: the scope is this reading's, and goes once it is over.
    scheduler_.post([done = std::move(session_->counting)] {});
    const auto next = counters ? rates_.next(device, *counters) : std::nullopt;
    if (!counters || next) {
        set_rates(next);
    }
}

void NetworkManager::set_rates(std::optional<std::pair<double, double>> rates) {
    if (!rates && !snapshot_.rx_rate && !snapshot_.tx_rate) {
        return;
    }
    snapshot_.rx_rate = rates ? std::optional(rates->first) : std::nullopt;
    snapshot_.tx_rate = rates ? std::optional(rates->second) : std::nullopt;
    notifier_.notify();
}

} // namespace lunebar::services::network
