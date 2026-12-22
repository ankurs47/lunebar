#pragma once

#include "lunebar/core/engine.hpp"

#include <cstddef>
#include <memory>
#include <unordered_map>

namespace lunebar::bridge {

/// Base class for all JS-owned host resources (`u32` handles live strictly in `bridge`).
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

    [[nodiscard]] core::HandleId insert(std::unique_ptr<Resource> resource);
    [[nodiscard]] Resource* get(core::HandleId id) const noexcept;

    template <typename T> [[nodiscard]] T* get_as(core::HandleId id) const noexcept {
        return dynamic_cast<T*>(get(id));
    }

    bool free(core::HandleId id);
    void clear() noexcept;

    [[nodiscard]] std::size_t live_count() const noexcept { return entries_.size(); }

private:
    core::HandleId next_id_ = 1;
    std::unordered_map<core::HandleId, std::unique_ptr<Resource>> entries_;
};

} // namespace lunebar::bridge
