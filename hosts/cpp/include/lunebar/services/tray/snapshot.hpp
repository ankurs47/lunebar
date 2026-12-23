#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lunebar::services::tray {

/// One StatusNotifierItem.
struct Item {
    /// Its bus name and object path, `":1.42/StatusNotifierItem"`.
    std::string id;
    /// SNI's `Id`, the app's own name for the item (`steam`, `nm-applet`).
    std::optional<std::string> sni_id;
    /// Its title, else its SNI id.
    std::optional<std::string> title;
    /// A theme icon name, or the path of a file (pixmaps are written out as PNG files).
    std::optional<std::string> icon;
    /// `active`, `passive` or `attention`.
    std::string_view status = "active";
    /// Plain text: the tooltip's title, then its description.
    std::optional<std::string> tooltip;
    bool has_menu = false;
    /// SNI `ItemIsMenu`: a click opens the menu.
    bool menu_only = false;

    [[nodiscard]] bool operator==(const Item&) const = default;
};

/// What the backend knows. `available` is the bar being registered as a host.
struct Snapshot {
    bool available = false;
    /// In order of registration.
    std::vector<Item> items;

    [[nodiscard]] bool operator==(const Snapshot&) const = default;
};

/// One dbusmenu entry; invisible entries are left out.
struct MenuEntry {
    int id = 0;
    /// Without mnemonic underscores.
    std::string label;
    /// As an item's: a theme name or a file.
    std::optional<std::string> icon;
    bool enabled = true;
    bool separator = false;
    /// `check` or `radio`.
    std::optional<std::string_view> toggle;
    bool checked = false;
    /// It opens a submenu, whose entries may only come when it is opened.
    bool submenu = false;
    std::vector<MenuEntry> children;

    [[nodiscard]] bool operator==(const MenuEntry&) const = default;
};

} // namespace lunebar::services::tray
