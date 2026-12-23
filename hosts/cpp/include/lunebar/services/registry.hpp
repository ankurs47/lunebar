#pragma once

#include "lunebar/contract/value.hpp"
#include "lunebar/services/caps.hpp"
#include "lunebar/services/service.hpp"

#include <expected>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace lunebar::services {

/// Checks the value of a service's option, saying what it should be when it is wrong.
using CheckOption =
    std::function<std::expected<void, std::string>(std::string_view name, const contract::Value&)>;

/// How a service is made, and what `services.<name>` may hold for it.
struct ServiceSpec {
    std::string_view name;
    /// The options besides `linger` that `check` and the service's `set_option` take.
    std::vector<std::string_view> options;
    CheckOption check;
    /// Whether it has feeds, and so `linger`.
    bool lingers = true;
    std::function<std::shared_ptr<Service>()> make;
};

/// The process's services, by the name JS reaches them by (`svc.compositor`). Each starts on its
/// first access, with the options the config last gave it: those are checked when the config is
/// read, with no service, and applied when the service is made, so one nothing reads is never made
/// for its options, and at once to one that exists, where those the config omits go back to their
/// defaults.
class Registry {
public:
    Registry();
    ~Registry();

    Registry(const Registry&) = delete;
    Registry& operator=(const Registry&) = delete;

    /// Adds a service that is made on first access.
    void add(ServiceSpec spec);
    /// Adds a service that is always on and takes no options (the compositor).
    void add_always_on(std::shared_ptr<Service> service);

    /// The service `name`, made if it was not; none for a name no service has.
    [[nodiscard]] std::shared_ptr<Service> get(std::string_view name);
    /// The service `name` as the type it was made as: tests put fake backends behind it.
    template <typename S> [[nodiscard]] std::shared_ptr<S> typed(std::string_view name) {
        return std::dynamic_pointer_cast<S>(get(name));
    }

    /// Applies `services.<name>` from the config; the error names the option at fault. A service
    /// not made yet takes its options when it is; a made one takes them now.
    [[nodiscard]] std::expected<void, std::string> configure(std::string_view name,
                                                             const contract::Value& options);
    /// Applies the config's whole `services`: a service it omits goes back to its defaults, as
    /// after a reload that dropped its options. Nothing changes unless all of it is right.
    [[nodiscard]] std::expected<void, std::string> configure_all(const contract::Value& services);

    /// Each started service with its subscribers and its feeds' states, for `lunebar msg
    /// services`.
    [[nodiscard]] contract::Value describe() const;

    /// What the compositor backend can provide; none holds until it is started.
    [[nodiscard]] const Caps& caps() const noexcept { return caps_; }
    void set_caps(Caps caps) noexcept { caps_ = caps; }

private:
    class Slot;

    [[nodiscard]] Slot* find(std::string_view name);

    std::vector<std::unique_ptr<Slot>> slots_;
    Caps caps_;
};

} // namespace lunebar::services
