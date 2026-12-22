#include "lunebar/bridge/resource.hpp"

#include "lunebar/core/assert.hpp"

#include <utility>

namespace lunebar::bridge {

core::HandleId ResourceTable::insert(std::unique_ptr<Resource> resource) {
    LUNEBAR_PRE(static_cast<bool>(resource), "ResourceTable::insert requires a non-null resource");

    core::HandleId id = next_id_;
    while (id == 0 || entries_.contains(id)) {
        ++id;
    }
    next_id_ = (id + 1 == 0) ? 1 : id + 1;
    entries_.emplace(id, std::move(resource));
    return id;
}

Resource* ResourceTable::get(core::HandleId id) const noexcept {
    if (id == 0) {
        return nullptr;
    }
    if (auto it = entries_.find(id); it != entries_.end()) {
        return it->second.get();
    }
    return nullptr;
}

bool ResourceTable::free(core::HandleId id) {
    return entries_.erase(id) > 0;
}

void ResourceTable::clear() noexcept {
    entries_.clear();
}

} // namespace lunebar::bridge
