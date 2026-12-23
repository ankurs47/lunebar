#include "system_fake.hpp"

#include "lunebar/contract/host_error.hpp"
#include "lunebar/services/system/service.hpp"

namespace lunebar::app {

using contract::Value;
using namespace services::system;

namespace {

std::optional<double> number(const Value& value, std::string_view key) {
    return value.get(key).as_f64();
}

std::string text(const Value& value, std::string_view key) {
    return std::string(value.get(key).as_str().value_or(""));
}

std::uint64_t bytes(const Value& value, std::string_view key) {
    return static_cast<std::uint64_t>(number(value, key).value_or(0));
}

Memory memory_of(const Value& value) {
    return {.total = bytes(value, "total"),
            .available = bytes(value, "available"),
            .cached = bytes(value, "cached"),
            .swap_total = bytes(value, "swap_total"),
            .swap_free = bytes(value, "swap_free")};
}

Core core_of(const Value& value) {
    return {.id = text(value, "id"),
            .usage = number(value, "usage"),
            .frequency = number(value, "frequency")};
}

Disk disk_of(const Value& value) {
    return {.mount = text(value, "mount"),
            .device = text(value, "device"),
            .fs = text(value, "fs"),
            .total = bytes(value, "total"),
            .used = bytes(value, "used"),
            .available = bytes(value, "available")};
}

Process process_of(const Value& value) {
    return {.pid = static_cast<std::uint32_t>(number(value, "pid").value_or(0)),
            .name = text(value, "name"),
            .cpu = number(value, "cpu").value_or(0.0),
            .memory = bytes(value, "memory")};
}

template <typename Item, typename Make>
std::vector<Item> list_of(const Value& value, std::string_view key, Make make) {
    std::vector<Item> items;
    for (const auto& item : value.get(key).items()) {
        items.push_back(make(item));
    }
    return items;
}

} // namespace

Snapshot system_snapshot_of(const Value& value) {
    Snapshot snapshot;
    snapshot.available = value.get("available").as_bool().value_or(true);
    snapshot.cpu = number(value, "cpu");
    for (const auto& item : value.get("cpu_history").items()) {
        if (const auto cpu = item.as_f64()) {
            snapshot.cpu_history.push_back(*cpu);
        }
    }
    if (const auto model = value.get("cpu_model").as_str()) {
        snapshot.cpu_model = std::string(*model);
    }
    if (const auto threads = number(value, "threads")) {
        snapshot.threads = static_cast<std::uint32_t>(*threads);
    }
    if (!value.get("memory").is_null()) {
        snapshot.memory = memory_of(value.get("memory"));
    }
    if (const auto load = value.get("load").items(); load.size() == 3) {
        snapshot.load =
            std::array<double, 3>{load[0].as_f64().value_or(0.0), load[1].as_f64().value_or(0.0),
                                  load[2].as_f64().value_or(0.0)};
    }
    snapshot.uptime = number(value, "uptime");
    snapshot.cores = list_of<Core>(value, "cores", core_of);
    snapshot.cpu_frequency = number(value, "cpu_frequency");
    snapshot.disks = list_of<Disk>(value, "disks", disk_of);
    snapshot.processes = list_of<Process>(value, "processes", process_of);
    return snapshot;
}

void SystemFake::set(const Value& snapshot) {
    fake_->set(system_snapshot_of(snapshot));
    if (!std::exchange(installed_, true)) {
        registry_.typed<SystemService>("system")->use_backend(fake_);
    }
}

Value SystemFake::take_requests() {
    throw contract::HostError::invalid("no fake requests for 'system'");
}

Value SystemFake::following() {
    const auto& follow = fake_->following();
    return Value::object(
        {{"totals", follow.totals}, {"details", follow.details}, {"processes", follow.processes}});
}

} // namespace lunebar::app
