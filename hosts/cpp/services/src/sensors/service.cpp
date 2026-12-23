#include "lunebar/services/sensors/service.hpp"

#include "lunebar/contract/generated/service_tables.hpp"
#include "lunebar/services/options.hpp"
#include "lunebar/services/sensors/chips.hpp"

#include <algorithm>
#include <array>

namespace lunebar::services::sensors {

using contract::Value;

namespace {

/// The CPU's temperature by driver, best first: AMD's control temperature, the out-of-tree
/// zenpower's die, Intel's package, then ARM's SoC and the firmware's zone (any of their inputs).
struct CpuSensor {
    std::string_view chip;
    std::optional<std::string_view> label;
};
constexpr std::array<CpuSensor, 5> kCpuSensors{{{"k10temp", "Tctl"},
                                                {"zenpower", "Tdie"},
                                                {"coretemp", "Package id 0"},
                                                {"cpu_thermal", std::nullopt},
                                                {"acpitz", std::nullopt}}};

using Choice = std::optional<std::pair<std::string, std::string>>;

bool is_temperature(const Reading& reading) {
    return reading.kind == Kind::Temperature;
}

// The chosen input when given (and there), else the first known CPU driver's.
const Reading* cpu_reading(const std::vector<Reading>& readings, const Choice& choice) {
    const auto find = [&](auto matches) -> const Reading* {
        const auto found = std::ranges::find_if(
            readings, [&](const Reading& r) { return is_temperature(r) && matches(r); });
        return found == readings.end() ? nullptr : &*found;
    };
    if (choice) {
        return find(
            [&](const Reading& r) { return r.chip == choice->first && r.label == choice->second; });
    }
    for (const auto& sensor : kCpuSensors) {
        if (const auto* const reading = find([&](const Reading& r) {
                return r.chip == sensor.chip && (!sensor.label || r.label == *sensor.label);
            })) {
            return reading;
        }
    }
    return nullptr;
}

Value number(std::optional<double> value) {
    return value ? Value(*value) : Value();
}

Value reading_of(const Reading& reading) {
    return Value::object({{"id", reading.id},
                          {"chip", reading.chip},
                          {"label", reading.label},
                          {"kind", name_of(reading.kind)},
                          {"value", reading.value},
                          {"high", number(reading.high)},
                          {"critical", number(reading.critical)}});
}

// The fields' values in the table's order.
std::vector<Value> values_of(const Snapshot& snapshot, const Choice& choice) {
    const auto* const cpu = cpu_reading(snapshot.readings, choice);
    contract::ValueArray list;
    list.reserve(snapshot.readings.size());
    for (const auto& reading : snapshot.readings) {
        list.push_back(reading_of(reading));
    }
    return {Value(!snapshot.readings.empty()), Value::array(std::move(list)),
            cpu != nullptr ? Value(cpu->id) : Value(),
            cpu != nullptr ? Value(cpu->value) : Value()};
}

struct Setting {
    std::optional<std::chrono::milliseconds> interval;
    Choice temperature;
};

std::expected<Setting, std::string> checked(std::string_view name, const Value& value) {
    if (name == "interval") {
        return interval(value).transform(
            [](auto every) { return Setting{.interval = every, .temperature = {}}; });
    }
    if (name == "temperature") {
        constexpr auto wanted = "{ chip, label }, such as { chip: 'k10temp', label: 'Tctl' }";
        const auto chip = value.get("chip").as_str();
        const auto label = value.get("label").as_str();
        if (!chip || !label) {
            return std::unexpected(wanted);
        }
        return Setting{.interval = {},
                       .temperature = std::pair(std::string(*chip), std::string(*label))};
    }
    return std::unexpected("not an option");
}

} // namespace

std::shared_ptr<SensorsService> SensorsService::make(core::Scheduler& scheduler,
                                                     std::shared_ptr<Backend> backend) {
    const std::shared_ptr<SensorsService> service(new SensorsService());
    service->backend_ = backend;
    service->backed_ = Backed<Snapshot, bool>::make(
        scheduler, contract::services::tables::kSensors, std::move(backend),
        [](const Feeds& feeds) { return feeds.running("sensors"); },
        [choice = service->choice_](const Snapshot& snapshot) {
            return values_of(snapshot, *choice);
        });
    return service;
}

void SensorsService::use_backend(std::shared_ptr<Backend> backend) {
    if (interval_) {
        backend->set_interval(*interval_);
    }
    backend_ = backend;
    backed_->use_backend(std::move(backend));
}

void SensorsService::set_choice(Choice choice) {
    *choice_ = std::move(choice);
    backed_->refresh();
}

std::expected<void, std::string> SensorsService::set_option(std::string_view name,
                                                            const Value& value) {
    const auto setting = checked(name, value);
    if (!setting) {
        return std::unexpected(setting.error());
    }
    if (setting->interval) {
        interval_ = setting->interval;
        backend_->set_interval(*interval_);
    } else {
        set_choice(setting->temperature);
    }
    return {};
}

void SensorsService::reset_option(std::string_view name) {
    if (name == "interval" && interval_) {
        interval_.reset();
        backend_->set_interval(kDefaultInterval);
    } else if (name == "temperature" && *choice_) {
        set_choice(std::nullopt);
    }
}

std::expected<void, std::string> SensorsService::check_option(std::string_view name,
                                                              const Value& value) {
    return checked(name, value).transform([](const Setting&) {});
}

ServiceSpec spec(core::Scheduler& scheduler, core::ThreadPool& pool) {
    return {.name = "sensors",
            .options = {"interval", "temperature"},
            .check = SensorsService::check_option,
            .lingers = true,
            .make = [&scheduler, &pool]() -> std::shared_ptr<Service> {
                return SensorsService::make(scheduler, Chips::make(scheduler, pool));
            }};
}

} // namespace lunebar::services::sensors
