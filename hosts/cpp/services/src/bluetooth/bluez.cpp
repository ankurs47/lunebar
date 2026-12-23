#include "lunebar/services/bluetooth/bluez.hpp"

#include "lunebar/core/log.hpp"
#include "lunebar/services/bluetooth/convert.hpp"

namespace lunebar::services::bluetooth {

namespace dbus = platform::dbus;

namespace {

constexpr auto kName = "org.bluez";

} // namespace

Bluez::Session::~Session() {
    ready->mark_failed(core::Error::failed("BlueZ isn't reachable"));
}

Bluez::Busy::Busy(std::weak_ptr<Bluez> bluez, std::string address)
    : bluez_(std::move(bluez)), address_(std::move(address)) {
    if (const auto self = bluez_.lock()) {
        ++self->busy_[address_];
        self->refresh();
    }
}

Bluez::Busy::~Busy() {
    const auto self = bluez_.lock();
    if (!self) {
        return;
    }
    if (const auto found = self->busy_.find(address_); found != self->busy_.end()) {
        if (--found->second == 0) {
            self->busy_.erase(found);
        }
    }
    // Later: this may run while a coroutine frame is destroyed, inside a reader's lease.
    self->refresh_later();
}

std::shared_ptr<Bluez> Bluez::make(core::Scheduler& scheduler, dbus::Bus bus) {
    return std::shared_ptr<Bluez>(new Bluez(scheduler, std::move(bus)));
}

Bluez::~Bluez() = default;

bool Bluez::connected() const noexcept {
    return session_ && session_->objects;
}

Glib::RefPtr<Gio::DBus::ObjectManagerClient> Bluez::client() const {
    return connected() ? session_->objects->client() : nullptr;
}

void Bluez::follow(const Follow& follow) {
    const auto was = std::exchange(follow_, follow);
    if (follow.any() && !session_) {
        start();
    } else if (!follow.any() && session_) {
        stop();
    }
    // From the scheduler: `follow` runs inside a reader's lease, and a snapshot published there
    // would land in the middle of that reader's computation.
    if (follow != was) {
        refresh_later();
    }
}

void Bluez::start() {
    session_ = std::make_unique<Session>();
    session_->opening.spawn(open, weak_from_this(), &scheduler_, bus_);
}

void Bluez::stop() {
    if (discovering_on_) {
        call_adapter(*std::exchange(discovering_on_, std::nullopt), "StopDiscovery", false);
    }
    session_->opening.request_stop();
    // A scope must not be freed from inside its own child: this may run in one.
    scheduler_.post([session = std::move(session_)] {});
}

core::Task<void> Bluez::open(std::stop_token stop, std::weak_ptr<Bluez> weak,
                             core::Scheduler* scheduler, dbus::Bus bus) {
    std::unique_ptr<dbus::Objects> objects;
    std::string failure;
    try {
        auto connection = co_await bus.connect(*scheduler, stop);
        objects = co_await dbus::Objects::open(
            *scheduler, std::move(connection), kName, "/",
            [weak](const dbus::Json& tree) {
                if (const auto self = weak.lock()) {
                    self->tree_changed(tree);
                }
            },
            stop);
    } catch (const core::Error& error) {
        if (stop.stop_requested()) {
            co_return;
        }
        failure = error.what();
    }
    if (const auto self = weak.lock(); self && !stop.stop_requested()) {
        if (objects) {
            self->opened(std::move(objects));
        } else {
            self->unreachable(failure);
        }
    }
}

void Bluez::opened(std::unique_ptr<dbus::Objects> objects) {
    if (!session_) {
        return;
    }
    session_->objects = std::move(objects);
    session_->ready->mark_ready();
    refresh();
}

// No client: requests waiting fail now, and the fields read unavailable rather than pending.
void Bluez::unreachable(const std::string& reason) {
    core::log_warn("bluetooth", "can't follow BlueZ: {}", reason);
    if (session_) {
        session_->ready->mark_failed(core::Error::failed("BlueZ isn't reachable"));
    }
    snapshot_ = {};
    notifier_.notify();
}

void Bluez::tree_changed(const dbus::Json& tree) {
    if (session_) {
        session_->tree = tree;
        refresh();
    }
}

void Bluez::refresh_later() {
    scheduler_.post([weak = weak_from_this()] {
        if (const auto self = weak.lock()) {
            self->refresh();
        }
    });
}

// Stopped, or not connected yet, the snapshot stays as it was.
void Bluez::refresh() {
    if (!connected()) {
        return;
    }
    session_->tree = session_->objects->tree();
    std::set<std::string, std::less<>> busy;
    for (const auto& [address, count] : busy_) {
        busy.insert(address);
    }
    auto next = snapshot_of(session_->tree, busy);
    keep_discovery(adapter_path(session_->tree), next.powered);
    snapshot_ = std::move(next);
    notifier_.notify();
}

} // namespace lunebar::services::bluetooth
