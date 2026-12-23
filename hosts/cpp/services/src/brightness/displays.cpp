#include "lunebar/services/brightness/displays.hpp"

#include "lunebar/core/log.hpp"
#include "lunebar/platform/dbus/call.hpp"
#include "lunebar/platform/dbus/logind.hpp"

#include <algorithm>
#include <format>

namespace lunebar::services::brightness {

namespace dbus = platform::dbus;

namespace {

// Backlight writes go through logind's `Session.SetBrightness`, which lets the session's user set
// a backlight without write access to sysfs.
core::Task<void> set_through_logind(core::Scheduler* scheduler, dbus::Bus bus,
                                    const std::string& name, std::uint32_t raw) {
    const auto connection = co_await bus.connect(*scheduler, {});
    const auto args = Glib::VariantContainerBase::create_tuple(
        {Glib::Variant<Glib::ustring>::create("backlight"),
         Glib::Variant<Glib::ustring>::create(name), Glib::Variant<std::uint32_t>::create(raw)});
    (void)co_await dbus::call(*scheduler, connection, dbus::logind::session(), "SetBrightness",
                              args, dbus::CallMode::NoAutoStart, {});
}

Write refused(const std::string& id) {
    throw core::Error::failed("no display " + id);
    co_return;
}

} // namespace

Display Displays::DdcMonitor::display() const {
    return {.id = std::format("ddc:{}", found.bus),
            .name = found.model.empty() ? "Monitor" : found.model,
            .kind = Kind::Ddc,
            .level = level,
            .output = found.output};
}

std::shared_ptr<Displays> Displays::make(core::Scheduler& scheduler, dbus::Bus bus,
                                         std::shared_ptr<Ddc> ddc, std::filesystem::path sys) {
    return std::shared_ptr<Displays>(
        new Displays(scheduler, std::move(bus), std::move(ddc), std::move(sys)));
}

// What `follow` does: starts what the feed needs, and stops everything when it needs nothing.
void Displays::follow(const Follow& follow) {
    follow_now(follow);
}

void Displays::follow_now(const Follow& follow) {
    const auto before = std::exchange(follow_, follow);
    if (!follow.levels) {
        stop();
        return;
    }
    if (!before.levels) {
        session_ = std::make_shared<Session>();
        start_backlights();
    }
    if (!before.levels || before.live != follow.live) {
        start_monitors(follow.live);
    }
}

void Displays::start_backlights() {
    refresh_backlights();
    session_->backlight_timer.start(scheduler_, kBacklightPeriod, [weak = weak_from_this()] {
        if (const auto self = weak.lock()) {
            self->refresh_backlights();
        }
    });
}

void Displays::refresh_backlights() {
    auto read = read_backlights(sys_);
    if (backlights_ != read) {
        backlights_ = std::move(read);
        publish();
    }
}

// Polls the monitors at the rate `live` asks for, finding them first when not yet found.
void Displays::start_monitors(bool live) {
    if (!ddc_on_ || !session_) {
        return;
    }
    if (monitors_.empty()) {
        detect();
    } else {
        read_monitors();
    }
    session_->ddc_timer.start(scheduler_, live ? kDdcLivePeriod : kDdcPeriod,
                              [weak = weak_from_this()] {
                                  if (const auto self = weak.lock()) {
                                      self->read_monitors();
                                  }
                              });
}

// A result that comes after the feed stopped, or DDC/CI was turned off, is abandoned with the
// session's tasks.
void Displays::detect() {
    if (std::exchange(detecting_, true) || !session_) {
        return;
    }
    session_->ddc_tasks->spawn(detect_in, weak_from_this(), ddc_);
}

core::Task<void> Displays::detect_in(std::stop_token stop, std::weak_ptr<Displays> weak,
                                     std::shared_ptr<Ddc> ddc) {
    std::vector<Monitor> found;
    try {
        found = co_await ddc->detect(stop);
    } catch (const core::Error& error) {
        if (stop.stop_requested()) {
            co_return;
        }
        core::log_info("brightness", "no DDC/CI monitors: {}", error.what());
    }
    if (const auto self = weak.lock(); self && !stop.stop_requested()) {
        self->detecting_ = false;
        self->detected(std::move(found));
    }
}

void Displays::detected(std::vector<Monitor> found) {
    keep_known(std::move(found));
    publish();
    read_monitors();
}

// Replaces the monitors with `found`; one on a bus already known keeps its level and range until
// it is read again, so a re-detection does not blank it.
void Displays::keep_known(std::vector<Monitor> found) {
    const auto known = std::exchange(monitors_, {});
    for (auto& monitor : found) {
        const auto before = std::ranges::find(
            known, monitor.bus, [](const DdcMonitor& each) { return each.found.bus; });
        DdcMonitor kept;
        kept.found = std::move(monitor);
        if (before != known.end()) {
            kept.level = before->level;
            kept.max = before->max;
            kept.writes = before->writes;
        }
        monitors_.push_back(std::move(kept));
    }
}

void Displays::read_monitors() {
    std::vector<std::uint32_t> buses;
    buses.reserve(monitors_.size());
    for (const auto& monitor : monitors_) {
        buses.push_back(monitor.found.bus);
    }
    for (const auto bus : buses) {
        read_monitor(bus);
    }
}

void Displays::read_monitor(std::uint32_t bus) {
    auto* const monitor = monitor_on(bus);
    if (monitor == nullptr || monitor->reading || !session_) {
        return;
    }
    monitor->reading = true;
    session_->ddc_tasks->spawn(read_in, weak_from_this(), ddc_, bus, monitor->writes);
}

core::Task<void> Displays::read_in(std::stop_token stop, std::weak_ptr<Displays> weak,
                                   std::shared_ptr<Ddc> ddc, std::uint32_t bus,
                                   std::uint64_t writes) {
    std::optional<std::pair<std::uint32_t, std::uint32_t>> read;
    try {
        read = co_await ddc->read(bus, stop);
    } catch (const core::Error& error) {
        if (stop.stop_requested()) {
            co_return;
        }
        core::log_info("brightness", "DDC/CI bus {}: {}; looking again", bus, error.what());
    }
    if (const auto self = weak.lock(); self && !stop.stop_requested()) {
        if (auto* const monitor = self->monitor_on(bus)) {
            monitor->reading = false;
        }
        self->monitor_read(bus, writes, read);
    }
}

void Displays::monitor_read(std::uint32_t bus, std::uint64_t writes,
                            const std::optional<std::pair<std::uint32_t, std::uint32_t>>& read) {
    if (!read) {
        detect();
        return;
    }
    if (auto* const monitor = monitor_on(bus); monitor != nullptr && monitor->writes == writes) {
        monitor->level = percent_of(read->first, read->second);
        monitor->max = read->second;
    }
    publish();
}

Displays::DdcMonitor* Displays::monitor_on(std::uint32_t bus) {
    const auto found = std::ranges::find(
        monitors_, bus, [](const DdcMonitor& monitor) { return monitor.found.bus; });
    return found == monitors_.end() ? nullptr : &*found;
}

void Displays::stop() {
    if (session_) {
        session_->backlight_timer.stop();
        session_->ddc_timer.stop();
        session_->ddc_tasks->request_stop();
        // A scope must not be freed from inside its own child: this may run in one.
        scheduler_.post([session = std::move(session_)] {});
    }
    forget_reads();
}

// Stops the DDC/CI polling and drops what is in flight.
void Displays::stop_ddc() {
    if (session_) {
        session_->ddc_timer.stop();
        session_->ddc_tasks->request_stop();
        scheduler_.post([tasks = std::move(session_->ddc_tasks)] {});
        session_->ddc_tasks = std::make_unique<core::TaskScope>();
    }
    forget_reads();
}

// Nothing is in flight any more: a detection or a read may start again.
void Displays::forget_reads() {
    detecting_ = false;
    for (auto& monitor : monitors_) {
        monitor.reading = false;
    }
}

void Displays::publish() {
    Snapshot snapshot;
    for (const auto& backlight : backlights_) {
        snapshot.displays.push_back(backlight.display());
    }
    for (const auto& monitor : monitors_) {
        snapshot.displays.push_back(monitor.display());
    }
    if (snapshot != snapshot_) {
        snapshot_ = std::move(snapshot);
        notifier_.notify();
    }
}

Write Displays::set_level(const std::string& id, std::uint32_t level) {
    const auto colon = id.find(':');
    const auto kind = id.substr(0, colon);
    const auto rest = colon == std::string::npos ? std::string() : id.substr(colon + 1);
    if (kind == "backlight") {
        return set_backlight(rest, level);
    }
    if (kind == "ddc") {
        std::uint32_t bus = 0;
        const auto parsed = std::from_chars(rest.data(), rest.data() + rest.size(), bus);
        if (parsed.ec == std::errc() && parsed.ptr == rest.data() + rest.size()) {
            return set_monitor(bus, level);
        }
    }
    return refused(id);
}

Write Displays::set_backlight(const std::string& name, std::uint32_t level) {
    std::optional<std::uint32_t> max;
    for (const auto& backlight : backlights_) {
        if (backlight.name == name) {
            max = backlight.max;
        }
    }
    return write_backlight(&scheduler_, weak_from_this(), bus_, max, name, level);
}

Write Displays::write_backlight(core::Scheduler* scheduler, std::weak_ptr<Displays> weak,
                                dbus::Bus bus, std::optional<std::uint32_t> max, std::string name,
                                std::uint32_t level) {
    if (!max) {
        throw core::Error::failed("no backlight " + name);
    }
    std::optional<std::string> failure;
    try {
        co_await set_through_logind(scheduler, std::move(bus), name, raw_of(level, *max));
    } catch (const core::Error& error) {
        failure = error.what();
    }
    if (const auto self = weak.lock()) {
        self->refresh_backlights();
    }
    if (failure) {
        throw core::Error::failed(std::format("can't set backlight {}: {}", name, *failure));
    }
}

Write Displays::set_monitor(std::uint32_t bus, std::uint32_t level) {
    std::optional<std::pair<std::uint32_t, std::uint64_t>> sent;
    if (auto* const monitor = monitor_on(bus)) {
        sent.emplace(monitor->max, ++monitor->writes);
    }
    return write_monitor(weak_from_this(), ddc_, bus, sent, level);
}

Write Displays::write_monitor(std::weak_ptr<Displays> weak, std::shared_ptr<Ddc> ddc,
                              std::uint32_t bus,
                              std::optional<std::pair<std::uint32_t, std::uint64_t>> sent,
                              std::uint32_t level) {
    if (!sent) {
        throw core::Error::failed(std::format("no DDC/CI monitor on bus {}", bus));
    }
    try {
        co_await ddc->write(bus, raw_of(level, sent->first), {});
    } catch (const core::Error& error) {
        throw core::Error::failed(std::format("can't set DDC/CI bus {}: {}", bus, error.what()));
    }
    if (const auto self = weak.lock()) {
        self->monitor_written(bus, sent->second, level);
    }
}

// A write that a newer one has overtaken says nothing about where the level is going.
void Displays::monitor_written(std::uint32_t bus, std::uint64_t writes, std::uint32_t level) {
    if (auto* const monitor = monitor_on(bus); monitor != nullptr && monitor->writes == writes) {
        monitor->level = level;
        publish();
    }
}

void Displays::use_ddc(bool on) {
    if (std::exchange(ddc_on_, on) == on) {
        return;
    }
    if (!on) {
        stop_ddc();
        monitors_.clear();
        publish();
    } else if (follow_.levels) {
        start_monitors(follow_.live);
    }
}

} // namespace lunebar::services::brightness
