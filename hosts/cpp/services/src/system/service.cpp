#include "lunebar/services/system/service.hpp"

#include "lunebar/contract/generated/service_tables.hpp"
#include "lunebar/services/options.hpp"
#include "lunebar/services/system/monitor.hpp"

#include <array>
#include <utility>

namespace lunebar::services::system {

using contract::Value;

namespace {

Value number(std::optional<double> value) {
    return value ? Value(*value) : Value();
}

// Bytes as a JS number: exact up to 8 PiB.
Value bytes(std::uint64_t count) {
    return {static_cast<double>(count)};
}

Value percent(std::uint64_t part, std::uint64_t whole) {
    return whole > 0 ? Value(static_cast<double>(part) * 100.0 / static_cast<double>(whole))
                     : Value();
}

std::uint64_t minus(std::uint64_t whole, std::uint64_t part) {
    return whole > part ? whole - part : 0;
}

// A record's keys, all null: not read yet.
Value empty_record(std::span<const std::string_view> keys) {
    contract::ValueObject fields;
    for (const auto key : keys) {
        fields.emplace_back(std::string(key), Value());
    }
    return Value::object(std::move(fields));
}

// Used is what isn't available: the cache counts as free, as `free`'s "available" does.
Value memory_of(const std::optional<Memory>& memory) {
    if (!memory) {
        return empty_record(contract::services::tables::k_system_memory_req);
    }
    const auto used = minus(memory->total, memory->available);
    return Value::object({{"total", bytes(memory->total)},
                          {"used", bytes(used)},
                          {"available", bytes(memory->available)},
                          {"cached", bytes(memory->cached)},
                          {"percent", percent(used, memory->total)}});
}

// No swap is a total of 0 and a null percent, never 0%.
Value swap_of(const std::optional<Memory>& memory) {
    if (!memory) {
        return empty_record(contract::services::tables::k_system_swap_req);
    }
    const auto used = minus(memory->swap_total, memory->swap_free);
    return Value::object({{"total", bytes(memory->swap_total)},
                          {"used", bytes(used)},
                          {"percent", percent(used, memory->swap_total)}});
}

Value core_of(const Core& core) {
    return Value::object(
        {{"id", core.id}, {"usage", number(core.usage)}, {"frequency", number(core.frequency)}});
}

Value disk_of(const Disk& disk) {
    return Value::object({{"id", disk.mount},
                          {"mount", disk.mount},
                          {"device", disk.device},
                          {"fs", disk.fs},
                          {"total", bytes(disk.total)},
                          {"used", bytes(disk.used)},
                          {"available", bytes(disk.available)},
                          {"percent", percent(disk.used, disk.used + disk.available)}});
}

Value process_of(const Process& process, std::optional<std::uint64_t> total) {
    return Value::object({{"id", process.pid},
                          {"name", process.name},
                          {"cpu", Value(process.cpu)},
                          {"memory", bytes(process.memory)},
                          {"memory_percent", total ? percent(process.memory, *total) : Value()}});
}

template <typename Item, typename Make> Value list_of(const std::vector<Item>& items, Make make) {
    contract::ValueArray list;
    list.reserve(items.size());
    for (const auto& item : items) {
        list.push_back(make(item));
    }
    return Value::array(std::move(list));
}

Value load_of(const std::optional<std::array<double, 3>>& load) {
    if (!load) {
        return {};
    }
    return Value::array({Value((*load)[0]), Value((*load)[1]), Value((*load)[2])});
}

// The fields' values in the table's order.
std::vector<Value> values_of(const Snapshot& snapshot, std::chrono::milliseconds interval) {
    const auto total = snapshot.memory ? std::optional(snapshot.memory->total) : std::nullopt;
    contract::ValueArray history;
    for (const auto cpu : snapshot.cpu_history) {
        history.emplace_back(cpu);
    }
    return {Value(snapshot.available),
            number(snapshot.cpu),
            Value::array(std::move(history)),
            snapshot.cpu_model ? Value(*snapshot.cpu_model) : Value(),
            snapshot.threads ? Value(*snapshot.threads) : Value(),
            memory_of(snapshot.memory),
            swap_of(snapshot.memory),
            load_of(snapshot.load),
            number(snapshot.uptime),
            Value(std::chrono::duration<double>(interval).count()),
            list_of(snapshot.cores, core_of),
            number(snapshot.cpu_frequency),
            list_of(snapshot.disks, disk_of),
            list_of(snapshot.processes,
                    [total](const Process& process) { return process_of(process, total); })};
}

Follow follow_of(const Feeds& feeds) {
    return {.totals = feeds.running("totals"),
            .details = feeds.running("details"),
            .processes = feeds.running("processes")};
}

std::expected<std::chrono::milliseconds, std::string> checked(std::string_view name,
                                                              const Value& value) {
    if (name == "interval") {
        return interval(value);
    }
    return std::unexpected("not an option");
}

} // namespace

std::shared_ptr<SystemService> SystemService::make(core::Scheduler& scheduler,
                                                   std::shared_ptr<Backend> backend) {
    const std::shared_ptr<SystemService> service(new SystemService());
    service->backend_ = backend;
    service->backed_ =
        BackedSystem::make(scheduler, contract::services::tables::kSystem, std::move(backend),
                           follow_of, [shown = service->interval_](const Snapshot& snapshot) {
                               return values_of(snapshot, *shown);
                           });
    return service;
}

void SystemService::use_backend(std::shared_ptr<Backend> backend) {
    if (set_) {
        backend->set_interval(*set_);
    }
    backend_ = backend;
    backed_->use_backend(std::move(backend));
}

std::expected<void, std::string> SystemService::set_option(std::string_view name,
                                                           const Value& value) {
    const auto every = checked(name, value);
    if (!every) {
        return std::unexpected(every.error());
    }
    set_ = *every;
    *interval_ = *every;
    backend_->set_interval(*every);
    backed_->refresh();
    return {};
}

void SystemService::reset_option(std::string_view /*name*/) {
    if (!std::exchange(set_, std::nullopt)) {
        return;
    }
    *interval_ = kDefaultInterval;
    backend_->set_interval(kDefaultInterval);
    backed_->refresh();
}

std::expected<void, std::string> SystemService::check_option(std::string_view name,
                                                             const Value& value) {
    return checked(name, value).transform([](auto) {});
}

ServiceSpec spec(core::Scheduler& scheduler, core::ThreadPool& pool) {
    return {.name = "system",
            .options = {"interval"},
            .check = SystemService::check_option,
            .lingers = true,
            .make = [&scheduler, &pool]() -> std::shared_ptr<Service> {
                return SystemService::make(scheduler, Monitor::make(scheduler, pool));
            }};
}

} // namespace lunebar::services::system
