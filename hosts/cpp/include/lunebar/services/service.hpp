#pragma once

#include "lunebar/contract/value.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/services/feeds.hpp"
#include "lunebar/services/published.hpp"

#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>

namespace lunebar::services {

/// A built-in service (`docs/design/services.md`): a field table, the values it publishes, and the
/// methods JS calls on it. One instance per process, made on first access and kept across reloads.
/// A service that works on demand has feeds, leased by the JS wrapper while their fields are read;
/// the compositor is always on.
class Service {
public:
    virtual ~Service() = default;

    [[nodiscard]] virtual std::shared_ptr<Published> published() const = 0;

    /// Runs the method `method` of the table (or an item method's target) with `args`.
    virtual contract::Value call(std::string_view method, std::span<const contract::Value> args);

    /// Runs one of the table's async methods (or async item methods' targets): its result once
    /// the operation finishes. Errors are `action_failed`.
    [[nodiscard]] virtual core::Task<contract::Value>
    call_async(std::string method, contract::ValueArray args, std::stop_token stop);

    /// Its feeds; none for an always-on service.
    [[nodiscard]] virtual std::shared_ptr<Feeds> feeds() const { return nullptr; }

    /// Writes `value` to the writable `field` of the service, or of the item `id` in `list`.
    virtual void write(std::optional<std::string_view> list, const contract::Value& id,
                       std::string_view field, const contract::Value& value);

    /// Sets one of the options it takes from `services.<name>` (its slot's), besides `linger`; the
    /// error says what the value should be.
    [[nodiscard]] virtual std::expected<void, std::string> set_option(std::string_view name,
                                                                      const contract::Value& value);

    /// Takes the option `name` back to its default, when a reload's config leaves it out.
    virtual void reset_option(std::string_view name);
};

} // namespace lunebar::services
