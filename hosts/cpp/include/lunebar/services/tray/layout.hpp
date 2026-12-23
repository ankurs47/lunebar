#pragma once

// A dbusmenu layout (`GetLayout`'s `(ia{sv}av)`) as menu entries. Every property is optional with
// a default (visible, enabled, a standard entry); labels carry GTK mnemonics ("_Quit", "__" for an
// underscore); an icon is a theme name or PNG bytes, which are written out like a pixmap.

#include "lunebar/services/tray/snapshot.hpp"

#include <glibmm/variant.h>

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace lunebar::services::tray {

/// The visible children of the layout node `node`. Blocking (icons are written to `folder`).
[[nodiscard]] std::vector<MenuEntry> layout_children(const Glib::VariantBase& node,
                                                     const std::filesystem::path& folder);

/// `"_Quit"` as `"Quit"`; `"__"` is a literal underscore.
[[nodiscard]] std::string without_mnemonics(std::string_view label);

} // namespace lunebar::services::tray
