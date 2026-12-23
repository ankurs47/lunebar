#pragma once

#include "lunebar/services/compositor/fake.hpp"
#include "lunebar/services/compositor/items.hpp"
#include "lunebar/services/registry.hpp"

#include "service_fakes.hpp"

#include <memory>
#include <vector>

namespace lunebar::app {

/// The workspaces a test's snapshot lists: `{ id, index, name, output, active, focused, urgent }`
/// each; `index` is 1 where it says none.
[[nodiscard]] std::vector<services::compositor::Workspace>
fake_workspaces_of(const contract::Value& snapshot);
/// The windows a test's snapshot lists.
[[nodiscard]] std::vector<services::compositor::Window>
fake_windows_of(const contract::Value& snapshot);

/// The fake of `svc.compositor`: a snapshot `{ caps: [names], workspaces, windows }` replaces the
/// compositor's backend and sets what `bar.caps` holds. A command is a request, as text.
class CompositorFake final : public ServiceFake {
public:
    explicit CompositorFake(services::Registry& registry) : registry_(registry) {}

    void set(const contract::Value& snapshot) override;
    contract::Value take_requests() override;
    contract::Value following() override { return contract::Value::array({}); }

private:
    services::Registry& registry_;
    std::shared_ptr<services::compositor::FakeBackend> fake_ =
        std::make_shared<services::compositor::FakeBackend>();
};

} // namespace lunebar::app
