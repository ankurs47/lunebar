#include "geometry_handlers.hpp"

#include "lunebar/ui/widgets.hpp"

namespace lunebar::bridge {

// A widget JS freed already, or one that is not mapped, has no geometry.
contract::Value GeometryHandlers::geometry(std::uint32_t widget) {
    auto* const found = bridge_.find_widget(widget);
    return found != nullptr ? ui::geometry(*found) : contract::Value();
}

} // namespace lunebar::bridge
