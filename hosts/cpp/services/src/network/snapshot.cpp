#include "lunebar/services/network/snapshot.hpp"

#include "lunebar/core/error.hpp"

#include <algorithm>
#include <format>

namespace lunebar::services::network {

namespace {

// The error a request ends with, if the fake refuses it.
using Refusal = std::optional<std::string>;

Refusal join(Snapshot& snapshot, const Request& request) {
    const auto found = std::ranges::find(snapshot.networks, request.target, &Network::ssid);
    if (found == snapshot.networks.end()) {
        return "out of range";
    }
    if (!found->known && found->security != "open" && !request.password) {
        return "needs a password";
    }
    for (auto& network : snapshot.networks) {
        network.active = network.ssid == request.target;
        network.known = network.known || network.active;
    }
    return std::nullopt;
}

Refusal forget(Snapshot& snapshot, const Request& request) {
    const auto found = std::ranges::find(snapshot.networks, request.target, &Network::ssid);
    if (found == snapshot.networks.end()) {
        return "out of range";
    }
    if (!found->known) {
        return "not saved";
    }
    found->known = false;
    return std::nullopt;
}

void deactivate(Snapshot& snapshot, const std::string& link) {
    std::erase_if(snapshot.links, [&](const Link& each) { return each.id == link; });
    if (snapshot.primary == link) {
        snapshot.primary.reset();
    }
}

Refusal set_profile_active(Snapshot& snapshot, const std::string& uuid, bool active) {
    const auto found = std::ranges::find(snapshot.connections, uuid, &Profile::id);
    if (found == snapshot.connections.end()) {
        return "no such profile";
    }
    found->active = active;
    return std::nullopt;
}

Refusal apply(Snapshot& snapshot, const Request& request) {
    switch (request.type) {
    case Request::Type::SetWifi:
        snapshot.wifi_enabled = request.on;
        break;
    case Request::Type::Scan:
        break;
    case Request::Type::Join:
        return join(snapshot, request);
    case Request::Type::Forget:
        return forget(snapshot, request);
    case Request::Type::Deactivate:
        deactivate(snapshot, request.target);
        break;
    case Request::Type::Activate:
        return set_profile_active(snapshot, request.target, true);
    case Request::Type::DeactivateProfile:
        return set_profile_active(snapshot, request.target, false);
    }
    return std::nullopt;
}

Write refused(std::string reason) {
    throw core::Error::failed(std::move(reason));
    co_return;
}

} // namespace

std::string describe(const Request& request) {
    switch (request.type) {
    case Request::Type::SetWifi:
        return std::format("SetWifi({})", request.on);
    case Request::Type::Scan:
        return "Scan";
    case Request::Type::Join:
        return std::format("Join {{ ssid: \"{}\", password: {} }}", request.target,
                           request.password ? std::format("Some(\"{}\")", *request.password)
                                            : "None");
    case Request::Type::Forget:
        return std::format("Forget(\"{}\")", request.target);
    case Request::Type::Deactivate:
        return std::format("Deactivate(\"{}\")", request.target);
    case Request::Type::Activate:
        return std::format("Activate(\"{}\")", request.target);
    case Request::Type::DeactivateProfile:
        return std::format("DeactivateProfile(\"{}\")", request.target);
    }
    return {};
}

Write FakeBackend::send(Request request) {
    record(request);
    const auto refusal = update([&](Snapshot& snapshot) { return apply(snapshot, request); });
    return refusal ? refused(*refusal) : nothing_sent();
}

} // namespace lunebar::services::network
