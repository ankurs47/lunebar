# Dropdowns

A dropdown is a popover anchored to a bar widget.

## Decisions

- **`dropdown` is a prop on any widget, taking a blueprint or a function** that builds the content
  on each open, under an owner disposed on close. A blueprint is built per open like any other;
  the function is for state per open or `dd` (#175).
- **A command handler closes the dropdown it's in** (`on_click: ['systemctl', 'suspend']`).
- **One dropdown per widget, one open at a time** across all outputs.
- **Handlers reach their widget's dropdown through `self`,** their last argument:
  `self.dropdown.open()`; no implicit "current widget" (#213).
- **An anchor hidden by its own dropdown stays shown until the dropdown closes** (#213).
- **GtkPopover (xdg_popup with a grab) on every compositor,** Niri included (spike #5). No
  layer-shell overlays.
- **Keyboard interactivity `none`, `on-demand` only while an entry shows in the open dropdown**
  (#70), where `bar.caps.entry_keys` holds; elsewhere the bar never switches.
- **Built-in contents are functions in `bar.dropdowns`**, not string names.
- **No navigation API:** sub-views are a signal plus `w.stack` or `w.revealer`.

## Declaring a dropdown

```js
w.button(w.icon(bar.icon.volume_high), {
    name: 'mixer',
    dropdown: dd =>                  // dd.close(), dd.output, dd.bar
        w.column([
            w.slider(svc.audio.volume),     // a drag sets the writable volume
            w.each(svc.audio.sinks, sink_row),
        ]),
});
```

- Nothing is built before the first open; a closed dropdown holds no subscriptions, so feeds only
  it reads stop a linger period later (that's how the Wi-Fi scan runs only while open).
- Every open starts fresh: first page, rows folded, scrolled to top. State that should survive a
  close lives in a signal outside the function.

Options go through `w.dropdown(fn, options)`:

| Option | Default | Meaning |
| --- | --- | --- |
| `align` | `'auto'` | `start`, `center`, `end`; `auto` by the anchor's third of the output |
| `arrow` | `false` | GtkPopover's arrow |
| `class` | none | Extra popover classes besides `dropdown` and the widget's `name` |
| `max_height` | output height | Height before the content scrolls |
| `button` | `'left'` | Mouse button that opens it (the taskbar's app menu uses `'right'`); `'none'` opens it only from handlers, IPC or config code (the bell's centre) |

Built-in widgets bring their dropdown; `dropdown: false` removes it, a function replaces it, and
`bar.dropdowns.mixer(opts)` etc. reuse it elsewhere.

## Behaviour

- **Closes on:** an outside click (any output); a click on its anchor (the click isn't passed on,
  so the anchor toggles); `dd.close()`; `self.dropdown.close()` in the anchor's handlers; IPC or
  config code; Escape where keys arrive; the anchor disposed; its output removed; a reload.
- **An anchor hidden by its own dropdown stays until it closes.** Turning Bluetooth off from its
  dropdown, with the widget hidden while off, would otherwise close the dropdown under the
  pointer: the anchor's `visible` going false waits for the close, then applies. No user code.
- **Opening from a handler:** `on_click: (self) => item.menu_only.get() ? self.dropdown.open() :
  item.activate()`, for a dropdown opened on a condition or from another button.
- Clicking another bar widget while one is open only closes the open one, as in GTK apps.
- The anchor gets `.open`; `bar.dropdown.current` is the open dropdown's name or `null`.
- Only a shown anchor opens (GTK crashes on an unshown one; the host refuses).
- No built-in animation; the base CSS fades contents in over 150 ms.

## Sizing

- Opens away from the bar's edge; the gap is CSS `margin`. The compositor keeps it on the output.
- Natural content size; fixed widths are CSS `min-width`.
- Height capped at the output minus the bar and 16 px, or `max_height`. Every dropdown's content
  is wrapped in a scrolled window that scrolls past the cap.
- Resizes with its content and stays anchored (checked on Sway and Niri, #35).

**Testing:** headless Sway never configures a popup on an xdg_toplevel, so JS tests anchor in a
layer-shell window (`host.test_window`). Its seat has no pointer; clicks are tested in nested Sway.

## Sub-views

- **Unfold in place:** a signal of the unfolded row and a `w.revealer` per row (or `w.show`).
- **Pages:** a signal of the page name and a `w.stack`; reopening starts on the first page.

```js
dropdown: dd => {
    const page = bar.state('main');
    return w.stack(page, {
        main: w.button('Wi-Fi  ›', { on_click: () => page.set('wifi') }),
        wifi: w.column([w.button('‹ Back', { on_click: () => page.set('main') }),
                        bar.dropdowns.network()]),
    }, { transition: 'slide_left_right' });
},
```

## Keyboard

With keyboard interactivity `none`, Hyprland still gives the grabbing popover keys (Escape closes,
Tab and arrows move focus); Niri and Sway don't. `bar.caps.popup_keys` says which.

**Text entries (#70).** A `w.entry` asks for keys as it's mapped in a dropdown: the bar's window
goes to `on-demand` and the entry takes focus. As the last mapped entry in that dropdown unmaps
(the dropdown closes, or its page or `w.show` hides it), the bar goes back to `none` and the
compositor returns focus to the app. Dropdowns without an entry never switch. This is Rust's job
(`bridge/entries.rs`), not the config's.

- **Hyprland, Niri:** the entry gets keys, and focus returns to the app after Escape or an outside
  click (spike #5). `entry_keys` is true.
- **Sway, generic:** `entry_keys` is false and the bar stays at `none`; an entry builds but gets
  no keys. On Sway 1.12 switching after the click gives the entry nothing, and staying at
  `on-demand` loses keys after an outside click (spike #5). Widgets check `entry_keys` and fall
  back: the networks list says to use the editor for a new secured network.
- An entry in the bar itself gets no keys: only dropdowns switch.

## Opening from outside the bar

`lunebar msg open|close|toggle <name> [--output <o>]` and
`bar.dropdown.open/close/toggle(name, { output })`; `close()` with no name closes whichever is
open. The default output is the focused one, falling back to the first bar. Two widgets with one
name on a bar are a config error.

A dropdown opened from a keybinding has no fresh input serial; no compositor refuses its grab
(checked on Sway 1.12, Niri 26.04, Hyprland 0.57.2, #75), so it's the same popover however opened.

The `msg` commands reach JS through built-in handlers registered by boot.js beside `bar.ipc.on`'s;
a request during a reload goes to the runtime that results.
