#pragma once

#include "lunebar/bridge/bridge.hpp"
#include "lunebar/contract/generated/host_bindings.hpp"

namespace lunebar::bridge {

/// The `geometry` host function: where a mapped widget is in its window, for placing dropdowns.
class GeometryHandlers final : public contract::bindings::geometry::Handlers {
public:
    explicit GeometryHandlers(Bridge& bridge) noexcept : bridge_(bridge) {}

    contract::Value geometry(std::uint32_t widget) override;

private:
    Bridge& bridge_;
};

} // namespace lunebar::bridge
