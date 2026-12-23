#include "lunebar/services/tray/registry.hpp"

#include <giomm/dbusutils.h>
#include <glibmm/variant.h>

#include <algorithm>
#include <ranges>

namespace lunebar::services::tray {

std::optional<Address> parse_registration(std::string_view sender, std::string_view arg) {
    Address address;
    const auto slash = arg.find('/');
    if (slash == 0) {
        address = {.name = std::string(sender), .path = std::string(arg)};
    } else if (slash != std::string_view::npos) {
        address = {.name = std::string(arg.substr(0, slash)),
                   .path = std::string(arg.substr(slash))};
    } else {
        address = {.name = std::string(arg), .path = std::string(kDefaultPath)};
    }
    const bool valid = Gio::DBus::is_name(address.name) && address.path.size() > 1 &&
                       g_variant_is_object_path(address.path.c_str()) != 0;
    if (!valid) {
        return std::nullopt;
    }
    return address;
}

std::string id_of(const Address& address) {
    return address.name + address.path;
}

std::optional<Address> split_id(std::string_view id) {
    if (id.starts_with('/') || !id.contains('/')) {
        return std::nullopt;
    }
    return parse_registration("", id);
}

bool Registry::add(std::string id, std::string name) {
    if (std::ranges::any_of(items_, [&](const auto& item) { return item.first == id; })) {
        return false;
    }
    items_.emplace_back(std::move(id), std::move(name));
    return true;
}

std::vector<std::string> Registry::remove_name(std::string_view name) {
    std::vector<std::string> gone;
    std::erase_if(items_, [&](auto& item) {
        if (item.second != name) {
            return false;
        }
        gone.push_back(std::move(item.first));
        return true;
    });
    return gone;
}

std::vector<std::string> Registry::ids() const {
    return items_ | std::views::keys | std::ranges::to<std::vector>();
}

} // namespace lunebar::services::tray
