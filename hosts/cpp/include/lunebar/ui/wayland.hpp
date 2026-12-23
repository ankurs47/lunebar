#pragma once

#include <cstdint>
#include <map>
#include <string>

struct wl_display;

namespace lunebar::ui {

/// The connector name of each output GDK knows, by its `wl_output`'s protocol id: what links the
/// outputs a compositor protocol names to the bars' monitors. Empty without a Wayland display; a
/// monitor whose connector is not known yet is left out.
[[nodiscard]] std::map<std::uint32_t, std::string> wayland_connectors();

/// The default display's Wayland connection, which the compositor's protocols are spoken on; null
/// when GDK has no Wayland display.
[[nodiscard]] wl_display* wayland_display();

/// Whether the compositor has the layer-shell protocol bars are windows of.
[[nodiscard]] bool layer_shell_supported();

} // namespace lunebar::ui
