#include "lunebar/contract/resource.hpp"

#include "lunebar/core/assert.hpp"

#include <utility>

namespace lunebar::contract {

HandleId ResourceTable::insert(std::unique_ptr<Resource> resource) {
    LUNEBAR_PRE(static_cast<bool>(resource), "ResourceTable::insert requires a non-null resource");

    HandleId id = next_id_;
    while (id == 0 || entries_.contains(id)) {
        ++id;
    }
    next_id_ = (id + 1 == 0) ? 1 : id + 1;
    entries_.emplace(id, std::move(resource));
    return id;
}

Resource* ResourceTable::get(HandleId id) const noexcept {
    if (id == 0) {
        return nullptr;
    }
    if (auto it = entries_.find(id); it != entries_.end()) {
        return it->second.get();
    }
    return nullptr;
}

ResourceTable::~ResourceTable() {
    clear();
}

// The resource is destroyed after it leaves the map, so a destructor may free other handles.
bool ResourceTable::free(HandleId id) {
    const auto it = entries_.find(id);
    if (it == entries_.end()) {
        return false;
    }
    const auto doomed = std::move(it->second);
    entries_.erase(it);
    return true;
}

void ResourceTable::clear() noexcept {
    const auto doomed = std::exchange(entries_, {});
}

} // namespace lunebar::contract
