#pragma once

// A StatusNotifierItem's properties as an `Item` (the icon aside, which icons.hpp resolves). Apps
// fill them loosely: empty strings for "none", a menu path of "/" or "/NO_DBUSMENU" for no menu, a
// status in any case, a tooltip whose description is HTML-ish.

#include "lunebar/platform/dbus/properties.hpp"
#include "lunebar/services/tray/icons.hpp"
#include "lunebar/services/tray/snapshot.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lunebar::services::tray {

/// The item `id` from its properties, with its icon already resolved.
[[nodiscard]] Item item_of(std::string id, const platform::dbus::Properties& properties,
                           std::optional<std::string> icon);

/// The item's dbusmenu object, if it has one.
[[nodiscard]] std::optional<std::string> menu_path(const platform::dbus::Properties& properties);

/// SNI's `Status` (`Active`, `Passive`, `NeedsAttention`); an unknown or missing one is active.
[[nodiscard]] std::string_view status_of(std::optional<std::string_view> status);

/// Where the icon comes from: the attention icon while the item needs attention, if it has one.
[[nodiscard]] IconSource icon_source(const platform::dbus::Properties& properties);

/// SNI's `a(iiay)`: ARGB32 images, big-endian, of any sizes; malformed ones are left out.
[[nodiscard]] std::vector<Pixmap> pixmaps_of(const Glib::VariantBase& value);

/// SNI's `ToolTip`, `(icon name, pixmaps, title, description)`, as plain text: the title, then the
/// description without its markup.
[[nodiscard]] std::optional<std::string> tooltip_of(const Glib::VariantBase& value);

/// `text` with its tags taken out (`<br>` as a line break) and its entities decoded.
[[nodiscard]] std::string plain_text(std::string_view text);

} // namespace lunebar::services::tray
