#include "lunebar/services/registry.hpp"

#include "lunebar/core/log.hpp"
#include "lunebar/services/options.hpp"

#include <algorithm>
#include <format>
#include <utility>

namespace lunebar::services {

using contract::Value;
using contract::ValueArray;
using contract::ValueObject;
using Entries = ValueObject;

/// One service of the registry: its options as the config last gave them, and the service once
/// it is made.
class Registry::Slot {
public:
    explicit Slot(ServiceSpec spec) : spec_(std::move(spec)) {}
    Slot(std::string_view name, std::shared_ptr<Service> service)
        : spec_{.name = name, .options = {}, .check = {}, .lingers = false, .make = {}},
          service_(std::move(service)) {}

    [[nodiscard]] std::string_view name() const noexcept { return spec_.name; }
    [[nodiscard]] const std::shared_ptr<Service>& started() const noexcept { return service_; }

    // The service, made with the config's options on the first call.
    std::shared_ptr<Service> service() {
        if (!service_) {
            service_ = spec_.make();
            apply(*service_, true);
        }
        return service_;
    }

    // Checks `options` as `services.<name>`, keys and values, changing nothing.
    [[nodiscard]] std::expected<Entries, std::string> check(const Value& options) const {
        const auto* const entries = options.as_object();
        if (entries == nullptr) {
            return std::unexpected(std::format("services.{}: an object of options", spec_.name));
        }
        for (const auto& [key, value] : *entries) {
            if (auto checked = check_entry(key, value); !checked) {
                return std::unexpected(
                    std::format("services.{}.{}: {}", spec_.name, key, checked.error()));
            }
        }
        return *entries;
    }

    // Takes the checked `entries` as the config, and applies them to the service if it is made.
    void configure(Entries entries) {
        config_ = std::move(entries);
        if (service_) {
            apply(*service_, false);
        }
    }

private:
    [[nodiscard]] std::expected<void, std::string> check_entry(const std::string& key,
                                                               const Value& value) const {
        if (key == "linger" && spec_.lingers) {
            return linger(value).transform([](auto) {});
        }
        if (std::ranges::find(spec_.options, key) != spec_.options.end()) {
            return spec_.check(key, value);
        }
        return std::unexpected(unknown_option_message());
    }

    [[nodiscard]] std::string unknown_option_message() const {
        std::vector<std::string_view> names;
        if (spec_.lingers) {
            names.emplace_back("linger");
        }
        names.insert(names.end(), spec_.options.begin(), spec_.options.end());
        return unknown_option(names);
    }

    [[nodiscard]] const Value* given(std::string_view key) const {
        const auto found = std::ranges::find(config_, key, &Entries::value_type::first);
        return found != config_.end() ? &found->second : nullptr;
    }

    // A service just made is at its defaults already: only the config's options are set.
    void apply(Service& service, bool fresh) const {
        for (const auto key : spec_.options) {
            if (const auto* const value = given(key)) {
                if (auto set = service.set_option(key, *value); !set) {
                    core::log_warn(spec_.name, "services.{}.{}: {}", spec_.name, key, set.error());
                }
            } else if (!fresh) {
                service.reset_option(key);
            }
        }
        const auto feeds = service.feeds();
        if (!feeds) {
            return;
        }
        const auto* const wanted = given("linger");
        const auto parsed = wanted != nullptr
                                ? linger(*wanted)
                                : std::expected<std::chrono::milliseconds, std::string>(
                                      std::unexpected(std::string()));
        if (parsed) {
            feeds->set_linger(*parsed);
        } else if (!fresh) {
            feeds->set_linger(Feeds::kDefaultLinger);
        }
    }

    ServiceSpec spec_;
    std::shared_ptr<Service> service_;
    /// `services.<name>` as the config last gave it.
    Entries config_;
};

Registry::Registry() = default;
Registry::~Registry() = default;

void Registry::add(ServiceSpec spec) {
    slots_.push_back(std::make_unique<Slot>(std::move(spec)));
}

void Registry::add_always_on(std::shared_ptr<Service> service) {
    const auto name = service->published()->table().name;
    slots_.push_back(std::make_unique<Slot>(name, std::move(service)));
}

Registry::Slot* Registry::find(std::string_view name) {
    const auto found =
        std::ranges::find_if(slots_, [name](const auto& slot) { return slot->name() == name; });
    return found != slots_.end() ? found->get() : nullptr;
}

std::shared_ptr<Service> Registry::get(std::string_view name) {
    auto* const slot = find(name);
    return slot != nullptr ? slot->service() : nullptr;
}

std::expected<void, std::string> Registry::configure(std::string_view name, const Value& options) {
    auto* const slot = find(name);
    if (slot == nullptr) {
        return std::unexpected(std::format("services.{}: no such service", name));
    }
    auto checked = slot->check(options);
    if (!checked) {
        return std::unexpected(std::move(checked.error()));
    }
    slot->configure(*std::move(checked));
    return {};
}

std::expected<void, std::string> Registry::configure_all(const Value& services) {
    const auto* const entries = services.as_object();
    if (entries == nullptr) {
        return std::unexpected("services: an object of services");
    }
    for (const auto& [name, options] : *entries) {
        if (find(name) == nullptr) {
            return std::unexpected(std::format("services.{}: no such service", name));
        }
    }
    const Value none = Value::object();
    std::vector<std::pair<Slot*, Entries>> checked;
    for (const auto& slot : slots_) {
        const auto given = std::ranges::find(*entries, slot->name(), &Entries::value_type::first);
        auto options = slot->check(given != entries->end() ? given->second : none);
        if (!options) {
            return std::unexpected(std::move(options.error()));
        }
        checked.emplace_back(slot.get(), *std::move(options));
    }
    for (auto& [slot, options] : checked) {
        slot->configure(std::move(options));
    }
    return {};
}

Value Registry::describe() const {
    ValueArray described;
    for (const auto& slot : slots_) {
        const auto& service = slot->started();
        if (!service) {
            continue;
        }
        ValueArray feeds;
        if (const auto of = service->feeds()) {
            for (const auto& feed : of->describe()) {
                constexpr std::array states = {"stopped", "lingering", "running"};
                feeds.emplace_back(
                    Value::object({{"name", Value(feed.name)},
                                   {"state", Value(states[static_cast<std::size_t>(feed.state)])},
                                   {"readers", Value(static_cast<std::int64_t>(feed.leases))}}));
            }
        }
        described.emplace_back(Value::object(
            {{"name", Value(service->published()->table().name)},
             {"subscribers",
              Value(static_cast<std::int64_t>(service->published()->subscriber_count()))},
             {"feeds", Value::array(std::move(feeds))}}));
    }
    return Value::array(std::move(described));
}

} // namespace lunebar::services
