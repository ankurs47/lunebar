# Dropdowns

## Popovers on every compositor

**Decision: GtkPopover (an xdg_popup with a grab) is the dropdown on every compositor, Niri included.** Spike #5 verified popup grabs from a layer-shell bar on Niri 26.04 and Hyprland 0.57.2, so there is one dropdown code path. hyprland-focus-grab isn't needed: it only matters when a dropdown is a separate panel surface, not a popup. Layer-shell overlays are not built.

The Quickshell config uses overlays (popups/Popup.qml is a PanelWindow with exclusive keyboard focus) because Quickshell's PopupWindow doesn't grab. That was a Quickshell constraint, never a test of Niri.

| Approach | Dismiss on outside click | Keyboard input (filter boxes) | Size and position | Compositors |
| --- | --- | --- | --- | --- |
| GtkPopover (xdg_popup + grab) | Core xdg-shell grab | Yes, the grab gives the popup keyboard focus | Anchored to the widget; the compositor flips or slides it to stay on the output | Hyprland and Niri (verified); any with layer-shell popups |
| Layer-shell overlay + click-catcher | A full-output transparent layer catches the click | Yes, with exclusive keyboard focus | Anywhere on the output | Any with layer-shell |
| Layer-shell panel + hyprland-focus-grab | Compositor-managed grab | Yes | Anywhere on the output | Hyprland only |

The overlay's known limits: a click on another monitor doesn't dismiss it, exclusive keyboard focus blocks typing in apps until it closes, and it adds a full-output surface per open dropdown.

**Spike results (#5, 2 Dec 2026).** A Rust gtk4-layer-shell bar with GtkPopovers holding an entry, a slider and a 40-row list (420×500, from a 30 px bar), run in nested Niri 26.04, Hyprland 0.57.2 and Sway 1.12 driven by wlrctl and wtype, then tried by hand on Niri 26.04. Code and scripts: `spikes/popover-grab`.

| Check | Hyprland 0.57.2 | Niri 26.04 | Sway 1.12 |
| --- | --- | --- | --- |
| Outside click closes it, same output | Yes | Yes | Yes |
| Outside click closes it, another output | Yes | Not tested: one monitor here | Yes |
| Entry gets keys, bar keyboard `none` | Yes | No: keys go to the focused window | No: keys reach neither the entry nor the app |
| Entry gets keys, bar keyboard `on-demand` | Yes | Yes | Yes |
| Entry gets keys, bar `none` switched to `on-demand` while open | Yes | Yes | No (switching to `exclusive` doesn't help either) |
| Focus returns to the app on close | With `none` or the switch; with plain `on-demand` it stays on the bar | Same as Hyprland | Only with `on-demand` dropped to `none` for 100 ms on close, and only after Escape: after an outside click, keys are lost and the next open closes at once |
| Stays on its output at the edges | Yes, top and bottom bars | Yes, top and bottom bars | Yes, top bar |
| Larger than the bar | Yes | Yes | Yes |
| Open animation | None built in; a 150 ms CSS fade on the contents is acceptable; close is instant | Same | Not checked |

**Decision: keyboard interactivity `none` everywhere, and no text entries in dropdowns for now.** The bar never takes keyboard focus, so dropdowns are click-only (sliders, toggles, lists, buttons all work with `none`). The only entry in the Quickshell config's dropdowns is the Wi-Fi password; until text entries land, new secured networks are joined with `nmtui` or `nm-applet`. Text entries are [#70](https://github.com/ankurs47/lunebar/issues/70): the table shows the way on Hyprland and Niri (switch to `on-demand` while a dropdown with an entry is open, back to `none` on close), and Sway is still unsolved.

The click that dismisses a popover isn't passed on, so clicking another bar button closes the open dropdown without opening the next, as in GTK apps.
