#include "lunebar/contract/host_error.hpp"

#include <cctype>

namespace lunebar::contract {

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

HostError::HostError(HostErrorKind kind, const std::string& message, std::string reason)
    : std::runtime_error(message), kind_(kind),
      reason_(std::make_shared<const std::string>(reason.empty() ? default_reason(message)
                                                                 : std::move(reason))) {
}

HostError HostError::from_core(const core::Error& err) {
    switch (err.kind()) {
    case core::ErrorKind::InvalidArgument:
        return HostError::invalid(err.what());
    case core::ErrorKind::Cancelled:
        return HostError::cancelled(err.what());
    case core::ErrorKind::TimedOut:
    case core::ErrorKind::Missing:
    case core::ErrorKind::Failed:
        return HostError::failed(err.what());
    }
    std::unreachable();
}

void reject_nul(std::string_view text, std::string_view what) {
    if (text.contains('\0')) {
        throw HostError::invalid(std::format("{} can't hold a NUL character", what));
    }
}

} // namespace lunebar::contract
