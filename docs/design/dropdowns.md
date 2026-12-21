# Dropdowns

A dropdown is a popover anchored to a bar widget.

## Decisions

- **`dropdown` is a prop on any widget, taking a blueprint or a function** that builds the content
  on each open, under an owner disposed on close. A blueprint is built per open like any other;
  the function is for state per open or `dd`.
- **A command handler closes the dropdown it's in** (`on_click: ['systemctl', 'suspend']`).
- **One dropdown per widget, one open at a time** across all outputs.
- **Handlers reach their widget's dropdown through `self`,** their last argument:
  `self.dropdown.open()`; no implicit "current widget".
- **An anchor hidden by its own dropdown stays shown until the dropdown closes**.
- **GtkPopover (xdg_popup with a grab) on every compositor,** Niri included. No
  layer-shell overlays.
- **Keyboard interactivity `none`, `on-demand` only while an entry shows in the open dropdown**
  where `bar.caps.entry_keys` holds; elsewhere the bar never switches.
- **Built-in contents are functions in `bar.dropdowns`**, not string names.
- **No navigation API:** sub-views are a signal plus `w.stack` or `w.revealer`.
- **A text or icon anchor is held in a box** (`.anchor`), which takes the widget's common props:
  GTK presents a popover again at its content's new size only as an anchor with a layout manager
  is allocated, so on a bare image or label a dropdown keeps its opening size and clips what
  unfolds in it. Boxes, buttons, grids and overlays anchor as they are.
- **The dropdown context is on the `Owner`:** the anchor provides `{ close, anchor_owner,
  max_height }` (`max_height` is the cap it computes from the output and the `max_height` option)
  on the open dropdown's owner, and `dropdown_of(owner)` (`mount.dropdown`) reads it from
  there, so everything built under it sees it. Parts that need it (`w.actions` closes its
  dropdown, `w.panel` caps its body) read it with `dropdown_of(current_owner())` in `render`;
  `render` has no extra argument for it.
- **`w.panel` is the dropdown shell:** header (with `actions`), the `status` line under it, the
  body in a `ScrolledWindow` of its own capped at the dropdown's `max_height`, then a pinned
  footer; `width` is a tier (`--dropdown-width-sm/md/lg`). When a dropdown's content is one
  `w.panel` blueprint the anchor skips its own `.dropdown_scroll`, so only the body scrolls. A
  panel wrapped in a component isn't seen and sits in the outer scroll. While no body item is
  visible (`ChildVisibility` over the body's direct children, under `mount.owner`) it shows
  `empty`. The status line is the panel's: a dropdown's root column no longer gets one.

## The rest

Declaring a dropdown, its options, behavior, sizing, sub-views and opening from outside are the
docs site's reference: [docs/dropdowns.html](../dropdowns.html). The internals worth keeping here:

- Keyboard interactivity is Rust's job (`bridge/ui/entries.rs`), not the config's: a `w.entry` asks
  for keys as it's mapped in a dropdown, the bar's window goes to `on-demand` and the entry takes
  focus; as the last mapped entry unmaps, the bar goes back to `none` and the compositor returns
  focus to the app. Dropdowns without an entry never switch.
- A dropdown opened from a keybinding has no fresh input serial; no compositor refuses its grab
  (checked on Sway 1.12, Niri 26.04, Hyprland 0.57.2), so it's the same popover however opened.
- The `msg` commands reach JS through built-in handlers registered by boot.js beside
  `bar.ipc.on`'s; a request during a reload goes to the runtime that results.
