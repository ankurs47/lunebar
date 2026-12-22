#include "lunebar/core/error.hpp"

#include <cctype>

namespace lunebar::core {

namespace {

std::string default_reason(const std::string& message) {
    if (message.empty()) {
        return {};
    }
    std::string out = message;
    out[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(out[0])));
    return out;
}

} // namespace

Error::Error(ErrorKind kind, const std::string& message, std::string reason)
    : std::runtime_error(message), kind_(kind),
      reason_(std::make_shared<const std::string>(reason.empty() ? default_reason(message)
                                                                 : std::move(reason))) {
}

} // namespace lunebar::core
