#include "lunebar/services/compositor/items.hpp"

namespace lunebar::services::compositor {

std::optional<std::string> KeyboardLayouts::current_name() const {
    if (current && *current < names.size()) {
        return names[*current];
    }
    return std::nullopt;
}

void Items::publish(Lists lists) {
    lists_ = std::move(lists);
    changed();
}

} // namespace lunebar::services::compositor
