#pragma once

// What the watcher keeps: the items registered with it, in order, each with the bus name whose
// owner going removes it. Apps register loosely: a bus name (well-known or unique, the path then
// being `/StatusNotifierItem`), a bare object path (Electron, libappindicator: the sender is the
// name), or a name and path run together. The same item registered twice is listed once.

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lunebar::services::tray {

/// Where SNI items live when a registration names only the bus name.
inline constexpr std::string_view kDefaultPath = "/StatusNotifierItem";

/// A bus name and an object path.
struct Address {
    std::string name;
    std::string path;

    [[nodiscard]] bool operator==(const Address&) const = default;
};

/// The address a registration `arg` from `sender` means; none when it means nothing, or names
/// something that isn't a bus name or an object path (which D-Bus calls assert on).
[[nodiscard]] std::optional<Address> parse_registration(std::string_view sender,
                                                        std::string_view arg);

/// An item's id: its bus name and path, as the watcher lists it.
[[nodiscard]] std::string id_of(const Address& address);

/// The address in an id the watcher listed.
[[nodiscard]] std::optional<Address> split_id(std::string_view id);

class Registry {
public:
    /// Adds the item; false when it was listed already.
    bool add(std::string id, std::string name);
    /// Removes the items of bus name `name`; their ids.
    std::vector<std::string> remove_name(std::string_view name);
    [[nodiscard]] std::vector<std::string> ids() const;

private:
    /// `(id, bus name)`, in order of registration.
    std::vector<std::pair<std::string, std::string>> items_;
};

} // namespace lunebar::services::tray
