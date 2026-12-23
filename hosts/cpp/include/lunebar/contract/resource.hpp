#pragma once

#include "lunebar/contract/engine.hpp"

#include <cstddef>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace lunebar::contract {

/// Base class for all JS-owned host resources keyed by `HandleId`.
class Resource {
public:
    virtual ~Resource() = default;

    /// What `handle_counts` names it (`tokens`, `timers`, ...).
    [[nodiscard]] virtual std::string_view kind() const noexcept = 0;
};

/// Owns all live JS-visible host handles keyed by non-zero `u32` ids.
class ResourceTable {
public:
    ResourceTable() = default;
    ~ResourceTable();

    ResourceTable(const ResourceTable&) = delete;
    ResourceTable& operator=(const ResourceTable&) = delete;

    /// A fresh id, never 0 (JS's "none"); `put` fills it. A handle that reports with its own id
    /// reserves it first.
    [[nodiscard]] HandleId reserve() noexcept;
    void put(HandleId id, std::unique_ptr<Resource> resource);
    [[nodiscard]] HandleId insert(std::unique_ptr<Resource> resource);
    /// Removes a handle without destroying it, for one that ended by itself; null if unknown.
    [[nodiscard]] std::unique_ptr<Resource> take(HandleId id) noexcept;
    [[nodiscard]] Resource* get(HandleId id) const noexcept;

    template <typename T> [[nodiscard]] T* get_as(HandleId id) const noexcept {
        return dynamic_cast<T*>(get(id));
    }

    /// The id of the first handle of type `T` that `matches`, in no particular order.
    template <typename T, typename Matches>
    [[nodiscard]] std::optional<HandleId> find(Matches matches) const {
        for (const auto& [id, resource] : entries_) {
            if (const auto* typed = dynamic_cast<const T*>(resource.get());
                typed != nullptr && matches(*typed)) {
                return id;
            }
        }
        return std::nullopt;
    }

    bool free(HandleId id);
    void clear() noexcept;

    [[nodiscard]] std::size_t live_count() const noexcept { return entries_.size(); }
    /// Live handles by kind, sorted by name.
    [[nodiscard]] std::map<std::string, std::size_t, std::less<>> counts() const;

private:
    HandleId next_id_ = 1;
    std::unordered_map<HandleId, std::unique_ptr<Resource>> entries_;
};

} // namespace lunebar::contract
