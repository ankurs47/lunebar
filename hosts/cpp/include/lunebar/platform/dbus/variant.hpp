#pragma once

#include <glib.h>

#include <nlohmann/json.hpp>

#include <expected>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lunebar::platform::dbus {

using Json = nlohmann::ordered_json;

struct UnrefVariant {
    void operator()(GVariant* variant) const noexcept { g_variant_unref(variant); }
};
/// A `GVariant` reference its owner drops.
using OwnedVariant = std::unique_ptr<GVariant, UnrefVariant>;

/// A variant as JSON: numbers as numbers (a non-finite double is null), strings, object paths and
/// signatures as strings, `a{..}` as an object (a key that is no string as its JSON text), other
/// arrays, tuples and dictionary entries as arrays, a `v` as what it holds, a maybe as its value or
/// null.
[[nodiscard]] Json to_json(GVariant* value);

/// `value` as a variant of `type`; an error says why it does not fit (a number out of range, an
/// object where an array is wanted). A `v` guesses its type from the JSON; `null` has none.
[[nodiscard]] std::expected<OwnedVariant, std::string> from_json(const Json& value,
                                                                 const GVariantType* type);

/// The tuple a method takes: `values` matched to its argument `signatures`, one each.
[[nodiscard]] std::expected<OwnedVariant, std::string>
arguments(std::span<const Json> values, std::span<const std::string> signatures);

/// A reply's, or a signal's, values.
[[nodiscard]] std::vector<Json> results(GVariant* reply);

} // namespace lunebar::platform::dbus
