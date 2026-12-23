#pragma once

#include "lunebar/contract/value.hpp"

#include <map>
#include <memory>
#include <string>
#include <string_view>

namespace lunebar::app {

/// A fake backend for one service, which a JS test drives through the three generic hooks
/// (`fake_service`, `service_requests`, `service_following`). Each service adds its own with its
/// layer.
class ServiceFake {
public:
    virtual ~ServiceFake() = default;

    /// Takes `snapshot` as what the backend reports; the first call puts the fake in place of the
    /// service's real backend.
    virtual void set(const contract::Value& snapshot) = 0;
    /// As `set`, for the snapshot a backend answers while it is followed (`{ on_follow: true }`).
    /// Returns false, and does nothing, for a service whose backend is not followed.
    virtual bool set_on_follow(const contract::Value& snapshot);
    /// What the service asked of the backend since the last call, as text or values.
    virtual contract::Value take_requests() = 0;
    /// What the backend is being followed for.
    virtual contract::Value following() = 0;
};

/// The fakes a test host has, by service name.
class ServiceFakes {
public:
    void add(std::string name, std::unique_ptr<ServiceFake> fake);

    /// `host.fake_service(name, snapshot, options)`. Throws `HostError::invalid` for a service
    /// with no fake.
    contract::Value fake_service(std::string_view name, const contract::Value& snapshot,
                                 const contract::Value& options);
    /// `host.service_requests(name)`.
    contract::Value requests(std::string_view name);
    /// `host.service_following(name)`.
    contract::Value following(std::string_view name);

private:
    [[nodiscard]] ServiceFake* find(std::string_view name);

    std::map<std::string, std::unique_ptr<ServiceFake>, std::less<>> fakes_;
};

} // namespace lunebar::app
