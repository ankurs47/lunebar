#pragma once

#include "lunebar/core/http.hpp"

#include <libsoup/soup.h>
#include <memory>

namespace lunebar::platform {

/// A libsoup message for `request`. libsoup asserts on a bad method or header, so they are checked
/// first. Throws `core::Error::invalid_argument` for those and `Error::failed` for a bad URL.
[[nodiscard]] std::shared_ptr<SoupMessage> make_soup_message(const core::HttpRequest& request);

} // namespace lunebar::platform
