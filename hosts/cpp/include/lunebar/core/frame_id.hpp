#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <variant>

namespace lunebar::core {

/// An id as a JSON number or string, the only kinds a protocol numbers its requests with.
using FrameId = std::variant<double, std::string>;

/// The value of `field` in the top-level object of the JSON `text` (a WebSocket message's request
/// id), read without building the rest: other values are skipped and the scan stops at the id, so
/// a broken rest of the text still has one. Nothing when `text` is not an object or has no such
/// number or string.
[[nodiscard]] std::optional<FrameId> find_frame_id(std::string_view text, std::string_view field);

} // namespace lunebar::core
