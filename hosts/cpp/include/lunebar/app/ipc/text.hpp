#pragma once

#include "lunebar/app/ipc/protocol.hpp"

#include <string>

namespace lunebar::app::ipc {

/// What `lunebar msg` prints for the bar's reply to `request`: tables for `outputs` and
/// `services`, `key: value` lines for `info`, one handler a line for a bare `call`, and what
/// a handler returned as it is (a string), nothing (null) or JSON.
[[nodiscard]] std::string text(const Request& request, const Json& result);

} // namespace lunebar::app::ipc
