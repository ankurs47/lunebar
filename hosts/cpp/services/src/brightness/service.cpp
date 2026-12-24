#include "lunebar/services/brightness/service.hpp"

#include "lunebar/contract/generated/service_tables.hpp"
#include "lunebar/contract/host_error.hpp"
#include "lunebar/core/log.hpp"
#include "lunebar/services/brightness/displays.hpp"

#include <algorithm>
#include <cmath>
#include <format>

namespace lunebar::services::brightness {

using contract::HostError;
using contract::Value;

namespace {

Value level_value(const std::optional<std::uint32_t>& level) {
    return level ? Value(static_cast<std::int64_t>(*level)) : Value();
}

Value display_value(const Display& display) {
    return Value::object({{"id", Value(display.id)},
                          {"name", Value(display.name)},
                          {"kind", Value(std::string(name_of(display.kind)))},
                          {"level", level_value(display.level)},
                          {"output", display.output ? Value(*display.output) : Value()}});
}

// The fields' values in the table's order.
std::vector<Value> values_of(const Snapshot& snapshot) {
    contract::ValueArray displays;
    for (const auto& display : snapshot.displays) {
        displays.push_back(display_value(display));
    }
    return {Value(!snapshot.displays.empty()),
            snapshot.displays.empty() ? Value() : level_value(snapshot.displays.front().level),
            Value::array(std::move(displays))};
}

Follow follow_of(const Feeds& feeds) {
    const bool live = feeds.running("live");
    return {.levels = live || feeds.running("levels"), .live = live};
}

struct Setting {
    std::optional<bool> ddc;
    std::optional<std::uint32_t> min;
};

std::expected<Setting, std::string> checked(std::string_view name, const Value& value) {
    if (name == "ddc") {
        const auto on = value.as_bool();
        if (!on) {
            return std::unexpected("true or false");
        }
        return Setting{.ddc = on, .min = std::nullopt};
    }
    if (name == "min") {
        const auto min = value.as_f64();
        if (!min || *min < 0.0 || *min > 100.0) {
            return std::unexpected("a level from 0 to 100");
        }
        return Setting{.ddc = std::nullopt, .min = static_cast<std::uint32_t>(std::round(*min))};
    }
    return std::unexpected("not an option");
}

} // namespace

std::shared_ptr<BrightnessService> BrightnessService::make(core::Scheduler& scheduler,
                                                           std::shared_ptr<Backend> backend) {
    const std::shared_ptr<BrightnessService> service(new BrightnessService());
    service->backend_ = backend;
    service->backed_ =
        Backed<Snapshot, Follow>::make(scheduler, contract::services::tables::kBrightness,
                                       std::move(backend), follow_of, values_of);
    // Each coalesced write asks the current backend for the level.
    service->setter_ = Setter::make(
        "brightness",
        [weak = std::weak_ptr(service)](const std::string& id, const Value& value) -> Write {
            const auto self = weak.lock();
            if (!self) {
                return nothing_sent();
            }
            const auto level = std::clamp<std::int64_t>(value.as_i64().value_or(0), 0, 100);
            return self->backend_->set_level(id, static_cast<std::uint32_t>(level));
        });
    return service;
}

void BrightnessService::use_backend(std::shared_ptr<Backend> backend) {
    backend->use_ddc(ddc_);
    backend_ = backend;
    backed_->use_backend(std::move(backend));
}

void BrightnessService::use_ddc(bool on) {
    ddc_ = on;
    backend_->use_ddc(on);
}

// The display a write goes to: the item's, or the first for `level`.
std::optional<Display> BrightnessService::target(std::optional<std::string_view> list,
                                                 const Value& id) const {
    const auto displays = backend_->snapshot().displays;
    if (!list) {
        return displays.empty() ? std::nullopt : std::optional(displays.front());
    }
    const auto found = std::ranges::find_if(
        displays, [&](const Display& display) { return Value(display.id) == id; });
    return found == displays.end() ? std::nullopt : std::optional(*found);
}

void BrightnessService::write(std::optional<std::string_view> list, const Value& id,
                              std::string_view field, const Value& value) {
    if (field != "level" || (list && *list != "displays")) {
        throw HostError::invalid(std::format("brightness: {} isn't writable", field));
    }
    const auto number = value.as_f64();
    if (!number || !std::isfinite(*number)) {
        throw HostError::invalid("brightness: level: a number from 0 to 100");
    }
    const auto level = static_cast<std::int64_t>(
        std::clamp(std::round(*number), static_cast<double>(min_), 100.0));
    backed_->feeds()->touch("levels");
    const auto display = target(list, id);
    if (!display) {
        core::log_warn("brightness", "no display to set");
        return;
    }
    setter_->write(display->id, Value(level), level_value(display->level));
}

std::expected<void, std::string> BrightnessService::set_option(std::string_view name,
                                                               const Value& value) {
    const auto setting = checked(name, value);
    if (!setting) {
        return std::unexpected(setting.error());
    }
    if (setting->ddc) {
        use_ddc(*setting->ddc);
    } else {
        min_ = *setting->min;
    }
    return {};
}

void BrightnessService::reset_option(std::string_view name) {
    if (name == "ddc") {
        if (!ddc_) {
            use_ddc(true);
        }
    } else {
        min_ = kDefaultMin;
    }
}

std::expected<void, std::string> BrightnessService::check_option(std::string_view name,
                                                                 const Value& value) {
    return checked(name, value).transform([](const Setting&) {});
}

ServiceSpec spec(core::Scheduler& scheduler, core::ProcessExecutor& executor) {
    return {.name = "brightness",
            .options = {"ddc", "min"},
            .check = BrightnessService::check_option,
            .lingers = true,
            .make = [&scheduler, &executor]() -> std::shared_ptr<Service> {
                return BrightnessService::make(
                    scheduler, Displays::make(scheduler, platform::dbus::Bus::system(),
                                              std::make_shared<Ddc>(executor)));
            }};
}

} // namespace lunebar::services::brightness
