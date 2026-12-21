# Built-in widgets

The standard widgets (R6), written in JS against the public API and embedded in the binary.
What each shows and takes is on the docs site: [docs/builtins.html](../builtins.html). Services
are in [services.md](services.md), primitives in [widgets.md](widgets.md).

## Decisions

- Twenty-three built-ins (below). A screenshot menu, Niri column dots and the overview button are
  examples; GitHub, Home Assistant and the like are dogfood custom widgets. Weather is a built-in:
  it needs no account or key, and every desktop wants it. The power menu too: logind's actions are
  `svc.power`'s anyway. Both are in the default bar: nothing else there locks or logs out, and the
  forecast needs no setup, though it asks Open-Meteo, and Nominatim for a GeoClue fix's name, with
  the location.
- **Examples** are folders in `examples/` that a user copies into the config folder: a module
  importing only `'lunebar'`, type-checked and tested in `tests/js/` like the built-ins. **They
  ship no CSS:** like the built-ins, their look is roles, tones, emphasis, variants, sizes and
  surfaces, so a theme needs no selector aimed at an example. They show what the API makes easy,
  so they stay short: the screenshot menu (`examples/screenshot/`, for Sway) is one `w.define`
  whose shot is a `bar.action` running grim and slurp through `bar.exec`, with `pick` finding the
  focused window; the stock watchlist (`examples/stocks/`) is a `bar.poll` of Yahoo Finance's
  spark API with a row per stock and a click through to its page.
- **Written in the public API:** each is a `w.define` in `js/builtins/`, and a file there
  imports only `lunebar/api.js` (the public API, what config code imports as `'lunebar'` less the built-ins) and other built-in files;
  `tests/builtin_imports.rs` fails on any other import. What a built-in needs and the API lacks
  is added to the API. `lunebar/index.js` loads them after the API and they join `w` then.
  `bar.dropdowns` wraps their contents with option checks, (`js/builtins/dropdowns.js`, exempt from the import rule).
- **Built-ins with a service** take `source` (any object with the service's signal for the
  widget), and go by every capability when given one; without one, a missing capability makes
  `render` return `null`, which builds nothing.
- **Called `w.<name>(options)`**, every option optional; the options object also takes common
  props, which replace the widget's own (`on_click`, `dropdown: false`).
- **Default `name` is the type**, so `lunebar msg toggle clock` and `collapse: ['media']` work.
  Two of one type on a bar need distinct names.
- **`source`** swaps in any object with the same signals.
- **Hidden, not broken:** a built-in builds nothing while its service is unavailable or a needed
  capability is missing.
- **Classes carry state, tones and emphasis the look**: a built-in's look is `tone`
  (thresholds through `bar.tone`), `emphasis` and the one `selected` state, never a color class;
  its state classes stay as hooks for a user's own CSS.
- **`format` options are functions**; the clock alone uses strftime.
- **Scrolling** moves one `scroll_step` (above 0) per notch; `up`/`right` raise.
- **Dropdowns are exported** as `bar.dropdowns.<name>(options)` for reuse. Costly data runs only
  while an open dropdown reads it.
- **Subscriptions follow being built, not shown.**
- **Tooltips** say what's shown in full and what other buttons do; `tooltip: null` removes them.
  Every bar built-in uses the structured tooltip (widgets.md), so the hints read alike: a hint
  shows only where its input does something (`w.notifications`' click under a daemon that has
  a panel or a history, which opens Lunebar's center).
- **Bar built-in states:** shuffle and repeat are `.selected`, never `.on`; a muted mic stays
  muted-looking while recording (muted wins over the danger tone); an urgent taskbar app is
  `tone: 'danger', variant: 'tinted'` (a color alone is lost on a full-color icon) and grouped
  apps are `.multiple`; an empty workspace reads `faint`; `w.urgent` is a clickable row toned
  danger, not a button styled by class name; `w.tray` takes the module's pill, no surface of its
  own; `w.network` says `Offline`, and `Connecting…` (`.connecting`, an info-toned icon) apart
  from it; performance is the accent, not danger (warning is the daemon holding a profile back);
  the notifications badge dims in do-not-disturb, whose tooltip keeps the unread count.
- **Dropdown built-ins are a `w.panel`** (widgets.md): calendar, power menu, tray menu, app menu,
  notification centre and weather. Their rows are `w.item`, their icon controls `w.icon_button`,
  their spacing `gap` steps and the panel's defaults, their width a panel tier; no pixel sizes. A
  destructive action asks for a second click with `confirm`: the power menu's log out, restart
  and shut down, the app menu's "Close all *n* windows", the notification centre's "Clear all".
  Each control arms on its own. The power menu with no action allowed shows the panel's empty
  state; the tray menu's failed read is toned danger, apart from "Loading…" and "Empty"; running
  a notification's action closes the centre; a one-window app's menu has one close, at its foot;
  the calendar's month name starts its row, so "Today" appearing doesn't move it. Times of day
  are 24-hour (`%H:%M`, the clock's default) in the calendar and the forecast alike.
- **Network, quick settings and the mixer follow the same rules.** The network dropdown and
  quick settings are a `w.panel` (quick settings shows its empty state when no service is
  available); the network editor button sits in the footer. Wi-Fi and VPN rows are `w.item`, a
  VPN's switch trailing and its error line only while there is one. Forgetting a saved network
  takes a second click. One password entry is open at a time, with a Connect button and an
  "Enter to connect" hint; clicking another network closes it. The networks list says
  "Scanning…" while the scan it starts on opening runs, then "No networks in range". An
  enterprise (802.1X) network says to set it up in the editor. Multi-value facts (addresses, DNS)
  take a line each and wrap; the rates have a fixed width in tabular figures. A quick-settings
  tile that's on is lit (`.tile.on`), its tooltip says its state, and a note under its name says
  what it's on for (the network, the devices) or "Off". The tiles are a two-column grid, an odd
  last tile across both; the radios' line comes first and a drawer opens right under it, over the
  other switches, so it reads as the tile's. A drawer slides (`w.revealer`), built as it opens and
  freed once shut, and shut for good when its radio goes off; a divider sets a tile's chevron apart from its switch. `mixer({ flat })` makes its
  inner sections flat, as quick settings embeds it in its Sound section; its devices are
  `w.item`s with a radio mark, their ports in the item's body under the name.
- **The Bluetooth dropdown scans only on request:** discovery drains power and floods the list,
  so "Search for devices" builds the nearby list, which holds `discovery` while it shows; opening
  the dropdown alone doesn't scan. Known devices (paired or connected) come first, a click
  connecting or disconnecting, forgetting on a second click. A click on a nearby device pairs it,
  then connects it; one pairing at a time, owned by the section, since a device leaves the
  nearby list once paired, while it still connects. No pairing agent: a device that asks for a
  code needs blueman's or the desktop's. Quick settings' Bluetooth tile opens the same two
  lists in its drawer.
- **Text entry only where `bar.caps.entry_keys` holds**: the Wi-Fi password. No other key
  handling.
- **The system dropdown** is the host: its name over the CPU model, uptime as the header's chip.
  Then a card each, as the other panels: CPU (usage as the figure, threads and clock, temperature
  and load beside, a bar per thread, the history graph captioned with its span: a config's own
  `history` without `seconds` has none), memory as one block (used of total, cache, swap),
  sensors, disks, and the busiest processes; an empty one hides. Sensors are a row per chip
  (`bar.dropdowns.sensors`), folded, with its hottest temperature; unfolded, each temperature with
  a `critical` is a bar against it, the rest facts. The number of sensors has no bound and a chip
  row does: a machine has a handful of chips. A config's own warning (a pump fan stopped) is the
  widget's `warning` option, a danger part on the bar and a banner in the dropdown. The widget's
  tooltip is the summary on every part: the CPU model, CPU with threads and load, memory with
  cache, swap, the shown temperature, uptime; `totals` fields only, so hovering starts no reads.
- Not v1: key navigation, cava. GPU stats are #342.

## The set

| Widget | Shows | Needs | Dropdown |
| --- | --- | --- | --- |
| `w.workspaces` | The output's workspaces | `workspaces` | |
| `w.focused_window` | Focused window's icon and title | `windows` | |
| `w.taskbar` | An icon per open app | `windows` | `app_menu` (right click) |
| `w.urgent` | Windows asking for attention | `windows`, `urgent` | |
| `w.keyboard_layout` | Current layout | `keyboard_layout` | |
| `w.mode` | Binding mode or submap | `modes` | |
| `w.tray` | StatusNotifierItems | `svc.tray` | each item's menu |
| `w.clock` | Date and time | | `calendar` |
| `w.weather` | Condition and temperature | network; `svc.location` unless pinned | `weather` |
| `w.volume` | Output (and mic) level | `svc.audio` | `mixer` |
| `w.network` | Connection and signal | `svc.network` | `network` |
| `w.bluetooth` | Adapter and connected devices | `svc.bluetooth` | `bluetooth` |
| `w.battery` | Laptop charge | `svc.battery` | |
| `w.peripherals` | Device batteries | `svc.battery.devices` | `peripherals` |
| `w.power_profile` | Power profile | `svc.power.profile` | (`bar.dropdowns.power_profiles`) |
| `w.power_menu` | A power icon | | `power_menu` |
| `w.media` | What's playing | `svc.media.player` | `media` |
| `w.system` | CPU, memory, temperature | `svc.system`, `svc.sensors` | `system` |
| `w.brightness` | Display brightness | `svc.brightness` | `brightness` |
| `w.stay_awake` | Idle inhibit | `svc.power` | |
| `w.quick_settings` | A gear | | `quick_settings` |
| `w.notifications` | Unread count and DND | `svc.notifications` | `notifications` (swaync: its own panel) |
| `w.errors` | Caught errors | | `errors` |

`bar.default_config` (planned):

```js
bars: { main: {
    left:   [w.workspaces(), w.taskbar(), w.focused_window()],
    center: [w.clock(), w.weather()],
    right:  [w.tray(),
             w.media(),
             w.group([w.volume(), w.brightness()]),
             w.network(), w.bluetooth(),
             w.system(),
             w.group([w.stay_awake(), w.power_profile(), w.battery(), w.peripherals()]),
             w.notifications(), w.power_menu()],
    collapse: ['focused_window', 'taskbar', 'media', 'system'],
} }
```

Rows above that aren't implemented yet stay listed because they're the plan: `keyboard_layout`,
`mode` and `errors` (the site marks them TODO). `quick_settings` is built without a theme switch (#269).
