#pragma once

#include "lunebar/contract/engine.hpp"

#include <cstddef>
#include <memory>
#include <unordered_map>

namespace lunebar::contract {

/// Base class for all JS-owned host resources keyed by `HandleId`.
class Resource {
public:
    virtual ~Resource() = default;
};

/// Owns all live JS-visible host handles keyed by non-zero `u32` ids.
class ResourceTable {
public:
    ResourceTable() = default;
    ~ResourceTable() = default;

    ResourceTable(const ResourceTable&) = delete;
    ResourceTable& operator=(const ResourceTable&) = delete;

    [[nodiscard]] HandleId insert(std::unique_ptr<Resource> resource);
    [[nodiscard]] Resource* get(HandleId id) const noexcept;

    template <typename T> [[nodiscard]] T* get_as(HandleId id) const noexcept {
        return dynamic_cast<T*>(get(id));
    }

    bool free(HandleId id);
    void clear() noexcept;

    [[nodiscard]] std::size_t live_count() const noexcept { return entries_.size(); }

private:
    HandleId next_id_ = 1;
    std::unordered_map<HandleId, std::unique_ptr<Resource>> entries_;
};

} // namespace lunebar::contract
