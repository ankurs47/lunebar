# Dropdowns

A dropdown is a popover anchored to a bar widget. The API and behaviour below were settled in #11;
how popovers work on each compositor (spike #5) follows in "Popovers on every compositor".

## Declaring a dropdown

**Decision: `dropdown` is a prop on any widget, and takes a function that builds the content.** The
function runs each time the dropdown opens, under an owner (see Reactivity in
[api.md](api.md)) that is disposed when it closes:

- Nothing is built before the first open, and a closed dropdown holds no subscriptions. Polls,
  effects and service holds started inside it stop on close, and the service feeds only it read
  stop a linger period later ([services.md](services.md#lifecycle)), which is how the Wi-Fi scan
  runs only while the network dropdown is open, without a special `shown` flag.
- Every open starts fresh: back on the first page, expanded rows folded, scrolled to the top.
- State that should outlive a close (a chosen tab) lives in a signal created outside the function.

Building per open is cheap at this size: the largest reference dropdown has about a hundred
widgets, and `w.image` caches what it fetches, so album art isn't downloaded again.

```js
w.button(w.icon('audio-volume-high-symbolic'), {
    name: 'mixer',
    dropdown: dd =>  // dd: this dropdown; dd.close() closes it; dd.output, dd.bar as in a component
        w.column([
            w.slider(svc.audio.volume, { on_change: v => svc.audio.volume.set(v) }),
            w.each(svc.audio.sinks, sink_row),
        ]),
});
```

Options go through `w.dropdown`, which is a value for the `dropdown` prop, not a widget of its own:
`dropdown: w.dropdown(dd => ..., { align: 'end' })`.

The content function comes first; the options below all have defaults.

| Option | Default | Meaning |
| --- | --- | --- |
| `align` | `"auto"` | Horizontal placement against the anchor: `"start"` (left edges aligned), `"center"`, `"end"`. `"auto"` is `start` for an anchor in the left third of the output, `end` in the right third, `center` in the middle, as in the Quickshell config |
| `arrow` | `false` | GtkPopover's arrow pointing at the anchor; CSS can style it but not turn it on or off |
| `class` | none | Extra classes on the popover, besides `dropdown` and the widget's `name` |
| `max_height` | the output's height | Height before the content scrolls; see Sizing |
| `button` | `"left"` | The mouse button that opens it: `"left"`, `"right"`, `"middle"`. The taskbar's app menu opens on a right click while a left click focuses the app ([builtins.md](builtins.md#wtaskbar)); the widget's handler for that button is replaced |

Rejected:

- A widget instead of a function (`dropdown: w.column([...])`), built with the bar and kept. Every
  dropdown on every output would hold widgets and subscriptions from startup, and the function form
  covers its uses. Passing a widget is an error that suggests wrapping it in a function.
- A standalone `w.dropdown(content, { anchor })` placed in the tree and pointing at another widget.
  Nothing needs a dropdown detached from the widget that opens it.
- String names for built-in dropdowns (`dropdown: 'calendar'`), below.

**Built-in dropdowns.** Built-in widgets come with their dropdown: the clock opens the calendar, the
volume widget the mixer, the network widget the Wi-Fi list. `dropdown: false` removes it and a
function replaces it. The contents are exported as functions in `bar.dropdowns`
(`bar.dropdowns.mixer(opts)`, `.network`, `.calendar`, ...; the list is in
[builtins.md](builtins.md#the-set)), so a config can reuse one: in a
quick-settings panel (#49) that unfolds the Wi-Fi list under its tile, or wrapped with extra rows.
This is how the Quickshell config shares `WifiDetails` between its Wi-Fi popup and quick settings.
A string registry would be a second namespace beside the language's own modules, so there are no
string names.

**One dropdown per widget.** A widget that needs two (left and right click) puts the second on a
child. The tray's right-click menus are ordinary dropdowns on each item's icon, drawn from its
dbusmenu ([builtins.md](builtins.md#wtray)).

## Behaviour

- **One open at a time**, across all outputs. Opening one, by click, IPC or config code, closes the
  other.
- **Closing:** a click outside it (any surface, any output); a click on its own anchor (the dismiss
  click isn't passed on, so the anchor doesn't reopen it, which makes the anchor a toggle);
  `dd.close()`, e.g. after "Suspend"; a close over IPC or from config code; Escape where the
  popover gets keys (see Keyboard); the anchor being hidden or disposed; its output going away; the
  config reloading.
- **Moving between dropdowns:** clicking another bar widget while one is open only closes the open
  one, as in GTK apps (see the end of "Popovers on every compositor"). Sliding the pointer across the
  bar to switch, as in a menu bar, is not in v1. `GtkPopoverMenuBar` does it within one surface, so
  it may work from a layer-shell bar, but it needs pointer motion over the bar during the grab, which
  no spike has checked. Revisit if clicking twice feels slow in daily use.
- **The anchor shows it's open:** it gets the `.open` class while its dropdown is open, and
  `bar.dropdown.current` is a signal of the open dropdown's name (`null` when none is open, or the
  open one's widget has no `name`).
- **Only a shown anchor opens:** a popover needs its anchor in a shown window, so opening the
  dropdown of a hidden widget, or of a bar not on screen, does nothing. (GTK crashes showing a
  popover on an unshown anchor; the host refuses it.)
- **Animation:** none built in (spike #5). The shipped CSS fades the contents in over 150 ms with
  `@keyframes`; closing is instant.

## Sizing and placement

- The dropdown opens away from the bar's edge: below a top bar, above a bottom bar. The gap is CSS
  (`margin` on `popover.dropdown`). The compositor flips or slides it to keep it on the output
  (spike #5).
- Its size is the content's natural size. Fixed widths are CSS: `min-width` on
  `popover.dropdown.wifi > contents`.
- Its height is capped at the output's height minus the bar and 16 px, or at `max_height` when
  smaller (the host's `geometry` gives the anchor's position and the window and output sizes).
  Lunebar wraps every dropdown's content in a scrolled window that shows a scrollbar only past the
  cap, so content is never cut off and a long list needs no `w.scroll` of its own. A `w.scroll`
  inside is still how one part scrolls under fixed rows (a network list under the Wi-Fi switch).
- The popover resizes with its content (a page switch, a row unfolding) and stays anchored;
  `w.stack` and `w.revealer` transitions animate the change. Checked in #35 by growing an open
  dropdown from 2 to 30 rows: it resizes and stays anchored on Sway 1.12 (nested) and Niri 26.04,
  and a 200-row list stops at the cap and scrolls; Hyprland is still to check.

**Testing popovers.** Headless Sway never configures a popup whose parent is an xdg_toplevel, and
GTK blocks waiting for that, so the JS tests show anchors in a layer-shell window
(`host.test_window`), as a bar does. Its seat has no pointer, so clicks are tested in nested Sway.

## Sub-views

There is no navigation API: a sub-view is a signal and a primitive inside the content function. The
Quickshell config uses both patterns:

- **Unfold in place** (quick settings: a tile's arrow unfolds its details under it and folds any
  other): a signal of the unfolded row's name, and a `w.revealer` per row, or `w.show` to build the
  details only while unfolded.
- **Pages with a back button** (a Wi-Fi tile leading to the network list): a signal of the page name
  and a `w.stack`. Since the content is built per open, the dropdown always reopens on its first
  page.

```js
dropdown: dd => {
    const page = bar.state('main');
    return w.stack(page, {
        main: w.column([
            w.button('Wi-Fi  ›', { on_click: () => page.set('wifi') }),
            w.button('Suspend', { on_click: () => { dd.close(); svc.power.suspend(); } }),
        ]),
        wifi: w.column([
            w.button([w.icon('go-previous-symbolic'), 'Wi-Fi'], { on_click: () => page.set('main') }),
            bar.dropdowns.network(),
        ]),
    }, { transition: 'slide_left_right' });
},
```

## Keyboard

The bar's keyboard interactivity stays `none` (below), so what a dropdown gets from the keyboard
depends on the compositor:

- **Hyprland** gives the grabbing popover keys even at `none` (spike #5): Escape closes it, and
  Tab and the arrow keys move between buttons with GTK's own focus handling.
- **Niri and Sway** send it no keys: it closes by click only.

`bar.caps.popup_keys` says which, so a dropdown can show key hints only where keys work.

Arrow-key navigation in lists, type-to-filter and the key hints in the Quickshell config all need
keys on every compositor, so they wait for #70 with text entries: whatever gives an entry keys gives
these too. A filter is then an entry plus a derived list, with no new API.

## Opening from outside the bar

The widget's `name` names its dropdown. `lunebar msg open|close|toggle <name> [--output <name>]`
(#75; all commands in [ipc.md](ipc.md)) and, from config code, `bar.dropdown.open/close/toggle(name, { output })` (for
a `bar.ipc.on` handler or another widget's `on_click`); `bar.dropdown.close()` with no name closes
whichever is open. Each output's bar has its own copy of every dropdown; the target is the focused
output's (the output of `svc.compositor.focused_workspace`, where `caps.workspaces`), falling back
to the first bar. Two widgets with the same name on one bar are reported as a config error, and
only the first opens by name.

Opened from a keybinding, the bar has had no recent input, so the popup grab carries no fresh
input serial. **Checked in #75 (6 Dec 2026): no compositor refuses it.** A dropdown opened with
`lunebar msg toggle` in a bar that never got pointer or keyboard input stays open, closes on the
next toggle and on an outside click, in nested Sway 1.12, Niri 26.04 and Hyprland 0.57.2, and in
headless Sway (`tests/smoke/ipc.sh`). So the dropdown is the same grabbing popover however it
opens, and the fallback (a popover without a grab) isn't needed. Quickshell's "peek" (open without
taking the keyboard) has no equivalent because Lunebar's dropdowns never take the keyboard.

The `msg` commands reach JS through a table of built-in command handlers beside `bar.ipc.on`'s,
out of `msg call`'s reach; boot.js registers them on the runtime's root owner, and they call
`bar.dropdown`. A request that arrives during a reload waits for it and goes to the runtime that
then runs.

## Popovers on every compositor

**Decision: GtkPopover (an xdg_popup with a grab) is the dropdown on every compositor, Niri included.** Spike #5 verified popup grabs from a layer-shell bar on Niri 26.04 and Hyprland 0.57.2, so there is one dropdown code path. hyprland-focus-grab isn't needed: it only matters when a dropdown is a separate panel surface, not a popup. Layer-shell overlays are not built.

The Quickshell config uses overlays (popups/Popup.qml is a PanelWindow with exclusive keyboard focus) because Quickshell's PopupWindow doesn't grab. That was a Quickshell constraint, never a test of Niri.

| Approach | Dismiss on outside click | Keyboard input (filter boxes) | Size and position | Compositors |
| --- | --- | --- | --- | --- |
| GtkPopover (xdg_popup + grab) | Core xdg-shell grab | Yes, the grab gives the popup keyboard focus | Anchored to the widget; the compositor flips or slides it to stay on the output | Hyprland and Niri (verified); any with layer-shell popups |
| Layer-shell overlay + click-catcher | A full-output transparent layer catches the click | Yes, with exclusive keyboard focus | Anywhere on the output | Any with layer-shell |
| Layer-shell panel + hyprland-focus-grab | Compositor-managed grab | Yes | Anywhere on the output | Hyprland only |

The overlay's known limits: a click on another monitor doesn't dismiss it, exclusive keyboard focus blocks typing in apps until it closes, and it adds a full-output surface per open dropdown.

**Spike results (#5, 2 Dec 2026).** A gtk4-layer-shell test bar with GtkPopovers holding an entry, a slider and a 40-row list (420×500, from a 30 px bar), run in nested Niri 26.04, Hyprland 0.57.2 and Sway 1.12 driven by wlrctl and wtype, then tried by hand on Niri 26.04. Details in issue #5.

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
