# Built-in widgets

The standard widgets of R6, specified in #16: what each shows, its options, the classes it sets,
what clicks and scrolling do, its dropdown, and what it needs. Parity reference: the author's
Quickshell bar (`~/.config/quickshell`, `bar/` and `popups/`, not published); each table names the
file it follows.
Built-ins are JavaScript written against the public API ([api.md](api.md)) and embedded in the
binary; the services they read are in [services.md](services.md), the primitives in
[widgets.md](widgets.md).

## Common rules

- **Called as `w.<name>(options)`**, every option optional. Options are one object that also takes
  the common props (`class`, `tooltip`, `on_click`, `dropdown`, ...); a common prop given here
  replaces the widget's own (an `on_click` replaces its click action, `dropdown: false` removes its
  dropdown). See [config.md](config.md#built-in-widgets-defaults-and-options).
- **Name.** A built-in's `name` defaults to its type (`clock`, `volume`), so
  `lunebar msg toggle clock` opens the calendar and `collapse: ['media']` drops the media widget.
  A `name` given replaces it for IPC and `collapse` and adds a class; the type class stays. Two of
  one type on a bar need distinct names (the duplicate-name rule in
  [dropdowns.md](dropdowns.md#opening-from-outside-the-bar)).
- **`source`** swaps in another service with the same signals ([services.md](services.md)).
- **Hidden, not broken.** A built-in builds nothing while its service is unavailable, or ever when
  a capability it `needs` is missing ([capabilities.md](capabilities.md#fallbacks)), so a
  `w.group` around it hides when it's empty.
- **Classes carry state, CSS carries looks.** Thresholds are options; colours are CSS on the state
  classes (`.battery.warning`). Every state class is listed per widget below.
- **Tooltips** say what the widget shows in full and what its other buttons do ("middle-click to
  mute"), as the reference does. `tooltip` replaces the text; `tooltip: null` removes it.
- **Formats are functions where text is composed.** A `format` option takes the item and returns a
  string (`format: p => p.title`), not a template language. The clock is the exception: strftime,
  which everybody knows.
- **Scrolling** moves one `scroll_step` per wheel notch or accumulated touchpad step; `up` and
  `right` raise.
- **Dropdowns** are exported as `bar.dropdowns.<name>(options)` taking the same dropdown options as
  the widget, for reuse in quick settings or a custom widget ([dropdowns.md](dropdowns.md)). Costly
  data runs because the open dropdown reads it, and stops after it closes (Wi-Fi scan, interface
  rates, media position, system details; [services.md](services.md#lifecycle)). Only intents are
  held: Bluetooth discovery after "Scan", fast DDC/CI reads while the brightness dropdown is open.
- **Subscriptions follow the widget being built, not shown.** A widget hidden by its own data, by
  `visible: false` or by `collapse` keeps reading, so it can come back.
- **Icons** are `bar.icon` names ([icons.md](icons.md)); the names below are the vocabulary each
  widget adds. App icons come from `app_id` lookup.
- **No text entry and no key handling** in v1 dropdowns (#70): what the reference does with keys
  (arrow navigation, a Wi-Fi password field) waits, and is noted where it's left out.

## The set

| Widget | Shows | Needs | Dropdown | Reference |
| --- | --- | --- | --- | --- |
| [`w.workspaces`](#wworkspaces) | The output's workspaces | `workspaces` | none | `Workspaces.qml` |
| [`w.focused_window`](#wfocused_window) | Focused window's icon and title | `windows` | none | `FocusedWindow.qml` |
| [`w.taskbar`](#wtaskbar) | An icon per open app | `windows` | `app_menu` (right click) | `Launcher.qml`, `AppMenu.qml` |
| [`w.urgent`](#wurgent) | Windows asking for attention | `windows`, `urgent` | none | `UrgentButton.qml` |
| [`w.keyboard_layout`](#wkeyboard_layout) | Current layout | `keyboard_layout` | none | (new) |
| [`w.mode`](#wmode) | Binding mode or submap | `modes` | none | (new) |
| [`w.tray`](#wtray) | StatusNotifierItems | `svc.tray` | each item's menu | `Tray.qml`, `TrayMenu.qml` |
| [`w.clock`](#wclock) | Date and time | | `calendar` | `Clock.qml`, `Calendar.qml` |
| [`w.volume`](#wvolume) | Output (and microphone) level | `svc.audio` | `mixer` | `Volume.qml`, `VolumeDetails.qml` |
| [`w.network`](#wnetwork) | Connection and signal | `svc.network` | `network` | `WifiButton.qml`, `WifiDetails.qml` |
| [`w.bluetooth`](#wbluetooth) | Adapter and connected devices | `svc.bluetooth` | `bluetooth` | `BluetoothButton.qml`, `BluetoothDetails.qml` |
| [`w.battery`](#wbattery) | The laptop's charge | `svc.battery` | none | `BatteryButton.qml` |
| [`w.peripherals`](#wperipherals) | The devices' batteries (mouse, keyboard, headset) | `svc.battery.devices` | `peripherals` | (new) |
| [`w.power_profile`](#wpower_profile) | CPU power profile | `svc.power.profile` | none (`bar.dropdowns.power_profiles` for panels) | `PowerMode.qml` |
| [`w.media`](#wmedia) | What's playing | `svc.media.player` | `media` | `MusicButton.qml`, `MusicMenu.qml` |
| [`w.system`](#wsystem) | CPU, memory, temperature | `svc.system` | `system` | `SystemButton.qml`, `SystemMenu.qml` |
| [`w.brightness`](#wbrightness) | Display brightness | `svc.brightness` | `brightness` | `BrightnessButton.qml`, `BrightnessDetails.qml` |
| [`w.stay_awake`](#wstay_awake) | Idle inhibit on or off | `svc.power` | none | `StayAwakeButton.qml` |
| [`w.quick_settings`](#wquick_settings) | A gear | | `quick_settings` | `QuickSettingsButton.qml`, `QuickSettingsMenu.qml` |
| [`w.notifications`](#wnotifications) | swaync's count and Do Not Disturb | `svc.swaync` | none (swaync's panel) | `NotificationButton.qml` |
| [`w.errors`](#werrors) | Errors Lunebar caught; nothing when none | | `errors` | (new) |

**Not built in**, from the reference:

- **Examples (#60):** the power menu and the screenshot menu, which run compositor-specific
  commands. **Example (#56):** the Niri column dots (`Columns.qml`), and with it the overview button;
  both are a few lines over `svc.compositor` and `bar.caps.columns`/`overview`.
- **Dogfood (#53):** weather, GitHub, stocks, Pi-hole, blocky, Home Assistant, running appliances,
  and the reference's machine-specific system readings (GPU, the CPU_OPT fan as a cooling alarm,
  Prometheus history, top processes, cava). They are the test of the custom-widget API.
- **Companion programs** ([README.md](README.md)): the clipboard menu (cliphist + fuzzel), the
  notification history and toasts (swaync), the lock screen.

`bar.default_config`, the fallback when a config fails to load and the starting point for
`bar.merge`:

```js
bars: { main: {
    left:   [w.workspaces(), w.focused_window()],
    center: [w.clock()],
    right:  [w.media(), w.tray(), w.notifications(),
             w.group([w.volume(), w.network(), w.bluetooth(), w.brightness(), w.peripherals(),
                      w.battery()]),
             w.quick_settings()],
    collapse: ['media', 'focused_window'],
} }
```

## Compositor

### `w.workspaces`

| | |
| --- | --- |
| Shows | A button per workspace on the bar's output, in index order, labelled with its name, else its index |
| Options | `output`: `'own'` (default) or `'all'`, every output's workspaces. `format`: `ws => string`, the label, given the workspace's current values as a plain object (`ws => ws.name ?? ws.index`). `apps`: `false` (default); `true` adds the icons of the workspace's windows after the label. `scroll`: `true` (default) switches to the next or previous workspace on this output |
| Classes | On each button: `.active` (shown on its output), `.focused` (the focused output's active one), `.urgent`, `.empty` (no windows; only with `caps.windows`) |
| Actions | Click: focus the workspace. Scroll: down or right the next workspace on the output, up or left the previous, stopping at the ends (Niri stacks workspaces downwards) |
| Dropdown | None |
| Needs | `workspaces`. Uses `windows` for `apps` and `.empty` (left out while there are windows and none has a `window.workspace`, the generic backend; a single window without one is skipped), `urgent` for `.urgent` |
| Icons | App icons |

The reference animates the active one's width and colour; here that's CSS transitions on `.active`.
Each button keeps its identity by workspace `id` (`w.each`), so the transition runs.

### `w.focused_window`

| | |
| --- | --- |
| Shows | The focused window's app icon and title |
| Options | `max_chars`: `50`, the title ellipsized past it. `icon`: `true`. `format`: `win => string`, the title. `output`: `'any'` (default), the focused window anywhere; `'own'`, the focused window only while it's on this bar's output |
| Classes | `.floating`, `.fullscreen` |
| Actions | Middle click: close the window. The tooltip is the whole title |
| Dropdown | None |
| Needs | `windows`. Hidden while no window has focus |
| Icons | App icon |

### `w.taskbar`

| | |
| --- | --- |
| Shows | An icon per open app, windows grouped by `app_id`, in order of first appearance; a window with no `app_id` is an icon of its own. Hidden while there are none |
| Options | `group`: `true` (default), one icon per app; `false`, one per window. `filter`: `'all'` (default), `'output'` (windows on this bar's output), `'workspace'` (on this output's active workspace) |
| Classes | On each icon: `.focused` (the app has the focused window), `.urgent`, `.open` while its menu is open |
| Actions | Click: focus the app, or, when it already has focus, its next window. Right click: the app menu. Middle click: nothing by default (`on_middle_click` sets one) |
| Dropdown | `app_menu`, on right click: the app's name and window count; its windows (title, workspace; click focuses; "bring here" moves it to this output's active workspace; × closes); "New window" and the app's desktop actions (`bar.apps.lookup`); "Close all *n* windows". Closes when the app's last window goes. Its content has the class `app_menu` |
| Needs | `windows`. Uses `move_windows` (without it, no "bring here"), `urgent` |
| Icons | App icons; `close`, `bring_here`, `new_window` |

The right-click dropdown is the reason for the `button` option of `w.dropdown`
([dropdowns.md](dropdowns.md#declaring-a-dropdown)). Each icon is its own anchor, so its name for
IPC is not useful; `bar.dropdown.open('taskbar')` is not supported.

### `w.urgent`

| | |
| --- | --- |
| Shows | An alert icon and the app icons of urgent windows that aren't focused, on any workspace or output |
| Options | none beyond the common ones |
| Classes | `.urgent` (always; for CSS symmetry with other widgets) |
| Actions | Click: focus the first. The tooltip lists their titles |
| Dropdown | None |
| Needs | `windows`, `urgent`. Hidden while none is urgent |
| Icons | `alert`; app icons |

### `w.keyboard_layout`

| | |
| --- | --- |
| Shows | The current layout, shortened |
| Options | `format`: `name => string`, default the first two letters of the layout's language in lower case (`'English (US)'` → `en`); `names`: `{ 'English (US)': 'us' }` overrides per layout. `icon`: `false` |
| Classes | none |
| Actions | Click: next layout. Scroll: next or previous. The tooltip is the full name and the list |
| Dropdown | None |
| Needs | `keyboard_layout`. Hidden while there's one layout |
| Icons | `keyboard` |

### `w.mode`

| | |
| --- | --- |
| Shows | The Sway binding mode or Hyprland submap |
| Options | `format`: `mode => string` |
| Classes | `.mode_<name>` with the mode's name (characters other than letters, digits, `-` and `_` become `_`), for per-mode colours |
| Actions | none |
| Dropdown | None |
| Needs | `modes`. Hidden in the default mode |
| Icons | none |

## Tray

### `w.tray`

| | |
| --- | --- |
| Shows | An icon per StatusNotifierItem, in order of registration |
| Options | `hidden`: items' ids, SNI ids (`sni_id`, which the reference's `tray.hidden` matches) or titles, or RegExps, to leave out. `passive`: `true` (default) shows items whose status is passive. `source`: a service with `items` in place of `svc.tray` |
| Classes | On each item: `.attention`, `.passive`, `.open` while its menu is open |
| Actions | Click: `activate()`, or the menu for a menu-only item (`menu_only`) or one whose `activate()` rejects (no primary action). Right click: the menu. Middle click: `secondary_activate()`. Scroll: `scroll(dir)`. The tooltip is the item's |
| Dropdown | The item's dbusmenu drawn in the bar's style (`tray_menu.js`, as the reference's `TrayMenu.qml`), in a dropdown classed `tray`: the app's icon and title, then its entries with icons, check and radio marks, separators; a submenu opens in place with a Back row. Read when it opens, a submenu again when opened; a click on an entry runs it and closes the menu. Not a `bar.dropdowns` entry, and not openable over IPC. Rejected: a `GtkPopoverMenu` from a `GMenuModel`, which shows no icon beside a label, needs a GAction per entry, and would sit outside the dropdown rules (one open at a time, `.open`) |
| Needs | `svc.tray` available. Hidden while there are no items |
| Icons | Items' own (themed name or pixmap) |

## Time

### `w.clock`

| | |
| --- | --- |
| Shows | The date and time, `'%a %d %b  %H:%M'` by default (the reference's) |
| Options | `format`: a `GLib.DateTime.format` string (strftime). `tooltip_format`: `'%A %d %B %Y'`. `timezone`: an IANA name, default local. `calendar`: options for the dropdown (below) |
| Classes | none |
| Actions | Click: the calendar |
| Dropdown | `calendar`: the weekday and date with the ISO week; the time to the second; the month between previous and next arrows and a "Today" button; `w.calendar` with week numbers. Scrolling over the month changes it. Options: `week_numbers` (`true`), `seconds` (`true`) |
| Needs | nothing |
| Icons | `chevron_left`, `chevron_right` |

The clock ticks on the minute boundary, or the second when `format` has seconds (`%S`, `%T`,
`%r`), aligned with `bar.poll(every, fn, { align: true })`. The calendar ticks seconds only while open. Parsing the
format decides the tick, so `%s` and `%c` count as seconds. (#48 named `jiff`; formats are GLib's.)

## Audio, network, Bluetooth

### `w.volume`

| | |
| --- | --- |
| Shows | The output level as an icon and percent; the microphone's beside it per `mic` |
| Options | `scroll_step`: `5`. `mic`: `'recording'` (default) shows the microphone while an app records, as a privacy indicator; `true` always (the reference); `false` never. `percent`: `true` shows the number. `streams`, `inputs`: the mixer's options. `source` |
| Classes | On the widget: `.muted`, `.mic_muted`, `.recording` (not with `mic: false`, which never reads the streams). The output and mic parts are `.output` and `.mic` |
| Actions | Click: the mixer. Middle click: mute or unmute the part clicked. Scroll: change the part under the pointer. Levels are set through `svc.audio`, with no OSD |
| Dropdown | `mixer` (`bar.dropdowns.mixer(options)`), as the reference's quick settings show sound: one row for the output, a mute chip, its name over the slider, the percent, and a chevron that unfolds the details in place (folded on each open): "Play on" with the sinks when there are several or one has several ports (click makes default, a check marks it; ports where a device has several); the input's row and its sources; "Applications": a row per stream, its app icon in the chip, app name and media title. Sliders reach `svc.audio.max_volume`. Options: `streams` (`true`), `inputs` (`true`), `source` |
| Needs | `svc.audio` available. Volume over 100% follows `services.audio.max_volume` |
| Icons | `bar.icon.volume(level, muted)`: `volume_muted`, `volume_low`, `volume_medium`, `volume_high`; `mic`, `mic_muted` |

### `w.network`

| | |
| --- | --- |
| Shows | An icon: the Wi-Fi signal, the cable on Ethernet, offline, or Wi-Fi off while the radio is off. A VPN swaps in the same icon with a lock drawn in (`wifi_strength_N_lock`, `ethernet_lock`): one icon either way, so nothing shifts. The name (SSID or profile; "offline", "Wi-Fi off") with `label: true`, and always in the tooltip ("Wi-Fi · Home · signal 64% · VPN Work") |
| Options | `label`: `false`; `true` shows the name. `max_chars`: `20`. `format`: `link => string`, given the link's current values, shown in place of the name (no `label: true` needed). `editor`: `['nm-connection-editor']`, the command the dropdown's "Network settings" button runs through `bar.spawn` (closing the dropdown first); `null` drops it. `source`: a service in place of `svc.network` |
| Classes | `.wifi`, `.ethernet`, `.vpn`, `.disconnected`, `.connecting`, `.limited` (connectivity isn't full), `.off` (Wi-Fi radio off and no wired link) |
| Actions | Click: the dropdown |
| Dropdown | `network` (`bar.dropdowns.network({ source, editor, on_launch })`): a header with the connection and a Wi-Fi switch (when `has_wifi`), then its parts, each exported for a config's own panel with `{ source }`: `network_connection` ("Connection": addresses, gateway, DNS, hardware address, live down and up rates, feed `rates`; hidden offline), `vpn_profiles` ("VPN": a switch per VPN profile, its failure under it; hidden without any. One at a time: a VPN that comes up turns the others off once it's up, so a failure keeps the one there was; a failed switch goes back; a switch can't be flipped again while it shows "Connecting…" or "Disconnecting…". `{ exclusive: false }` lets several run), `wifi_networks` (feed `networks`, scanning while shown and the radio is on): "Networks", those in range: the connected one first, tinted with an accent bar, its name bold over "Connected" and a tick; then the saved ones, marked with a bookmark (`saved`, tooltip "Saved"); then the rest, dimmer, a lock on those needing a password; by strength within each group, each with its signal and, unless connected, its strength. Saved profiles out of range aren't listed (the editor has them). A click joins a saved or open network, "Connecting…" and a spinner while it does, the reason under the row when it fails; a new secured one shows "Needs a password: use the editor" until #70. Last, the "Network settings" button, with the `settings` (gear) icon. The shown link is the first that isn't a VPN (a VPN rides on it). No disconnect button: the editor or a VPN switch does that |
| Needs | `svc.network` available |
| Icons | `bar.icon.wifi(strength)`: `wifi_strength_0`…`wifi_strength_4`, `wifi_off`; `ethernet` (a port), `ethernet_lock`, `network_offline`, `bar.icon.wifi(strength, { lock: true })`: `wifi_strength_0_lock`…`wifi_strength_4_lock`; `lock` (secured networks), `saved`, `check`, `settings` |

The reference's in-row password field is the one text entry in its dropdowns; it waits for #70.

### `w.bluetooth`

| | |
| --- | --- |
| Shows | The Bluetooth icon, and the number of connected devices when more than one |
| Options | `when_off`: `'show'` (default) or `'hide'` (the reference: shown only while powered, or while its dropdown is open). `count`: `true`. `manager`: `['blueman-manager']`; `null` drops the button |
| Classes | `.off`, `.connected` (any device connected) |
| Actions | Click: the dropdown. Middle click: power on or off |
| Dropdown | `bluetooth`: a header with a power switch; "Paired": connected first, each with its kind's icon, name, battery where reported, a spinner while `busy`, a tick while connected; a click connects or disconnects; "Scan" holds `discovery` and lists "New devices", a click pairs and connects (devices needing a PIN wait for #70); the manager button. Errors from `connect_device()` show under the row |
| Needs | `svc.bluetooth` available |
| Icons | `bluetooth`, `bluetooth_off`, `bluetooth_connected`; device kinds from BlueZ `icon` mapped to `headphones`, `headset`, `speaker`, `mouse`, `keyboard`, `gamepad`, `phone`, `bluetooth` (fallback); `bar.icon.battery(percent)` |

## Power

### `w.battery`

| | |
| --- | --- |
| Shows | The laptop battery's icon for the charge, and the percent. Other devices' batteries are `w.peripherals` |
| Options | `warning`: `20`. `critical`: `10` (the reference's thresholds). `percent`: `true`. `format`: `charge => string`, given `{ percent, state, on_battery, time_to_empty, time_to_full, rate }`, in place of the percent. `source`: a service in place of `svc.battery` |
| Classes | `.charging`, `.full`, `.plugged` (on AC, any state), `.warning` (at or below `warning`, above `critical`) and `.critical` (at or below `critical`), on battery only. Only the icon is tinted, as the reference does |
| Actions | The tooltip: "Battery 54% · 2 h 10 min left · 9.5 W", "· full in 40 min", "· plugged in, not charging", "Battery full" |
| Dropdown | None: the tooltip has the details. The devices are `w.peripherals`; the power profile is `w.power_profile` |
| Needs | `svc.battery` available (a laptop battery) |
| Icons | `bar.icon.battery(percent, { charging })`: `battery_10`…`battery_100` in tens, `battery_charging_10`…`battery_charging_100`, `battery_alert`, `battery_unknown` |

### `w.peripherals`

| | |
| --- | --- |
| Shows | One fixed icon, `devices`, whatever is connected, so it reads as "your devices" rather than one of them. No number: several devices have no one level to show |
| Options | `warning`: `20`. `critical`: `10`. `source`: a service in place of `svc.battery` |
| Classes | `.warning` while any device is at or below `warning` (and none at `critical`), `.critical` while any is at or below `critical`, not counting charging ones (a wireless mouse reports "full" unplugged, so only charging counts as plugged); `.charging` while any charges. Only the icon is tinted |
| Actions | Click: the dropdown. The tooltip: a line per device, "Logitech G305 100%", "MX Keys 15% · charging" |
| Dropdown | `peripherals` (`bar.dropdowns.peripherals({ source, warning, critical })`): "Devices", then a row per device: its kind's icon (`mouse`, `keyboard`, `headset`, `headphones`, `phone`, `gamepad`, `speaker`, else a battery for its level), its model and its level, the icon tinted while low or charging |
| Needs | A device in `svc.battery.devices` other than a laptop battery. Shown beside `w.battery` on a laptop, alone on a desktop |
| Icons | `devices`; the kinds above |

### `w.power_profile`

| | |
| --- | --- |
| Shows | The profile's icon and a short name (Saver, Bal, Perf), kept at one width by CSS (`min-width`) so switching doesn't move the bar |
| Options | `label`: `true`. `names`: `{ 'power-saver': 'Saver', balanced: 'Bal', performance: 'Perf' }`, merged over the defaults. `source`: a service in place of `svc.power` |
| Classes | `.power-saver`, `.balanced`, `.performance`; `.degraded` while performance is held back (the reference's orange dot, drawn by CSS on the icon) |
| Actions | Click: the next profile, round from performance to saver. Scroll: toward saver or performance, stopping at the ends. The tooltip names the profile and the degradation reason |
| Dropdown | None. The picker, the profiles as segments with the current one lit (a click picks one), is `bar.dropdowns.power_profiles({ source })` for quick settings or a config's own panel |
| Needs | `svc.power.profile` not `null` (power-profiles-daemon running) |
| Icons | `power_saver`, `power_balanced`, `power_performance` |

### `w.stay_awake`

| | |
| --- | --- |
| Shows | An eye: open while idle is inhibited, closed while not |
| Options | none beyond the common ones |
| Classes | `.active` while on |
| Actions | Click: toggle `svc.power.stay_awake`. The tooltip says what it does and the next click's effect |
| Dropdown | None |
| Needs | `svc.power` available. The inhibitor is the bar's own surface, so it holds while the bar runs |
| Icons | `stay_awake_on`, `stay_awake_off` |

## Media and system

### `w.media`

| | |
| --- | --- |
| Shows | A play or pause icon and "title - artist", ellipsized; the player's name when there's no title |
| Options | `max_chars`: `38`. `format`: `player => string`. `art`: `false`; `true` adds a small album art image before the text |
| Classes | `.playing`, `.paused` |
| Actions | Click: the dropdown. Middle click: play or pause. Scroll: next or previous track (off by default; `scroll: true`) |
| Dropdown | `media`: the player picker when several are open (chips, the playing one marked); album art (`w.image`, `fit: 'cover'`) or a placeholder; title, artist, album; a seek slider with position and length (feed `position`; no slider when the length is unknown or the player can't seek); shuffle, previous, play/pause, next, loop (each insensitive where `can` says no, shuffle and loop hidden when `null`); the player's volume slider when it has one |
| Needs | `svc.media.player` not `null`. Hidden while there's no player |
| Icons | `play`, `pause`, `skip_previous`, `skip_next`, `shuffle`, `repeat`, `repeat_once`, `music`; player app icon |

The reference's cava visualizer is left to a custom widget: it's a subprocess and a choice of tool.

### `w.system`

| | |
| --- | --- |
| Shows | CPU percent, memory percent and CPU temperature, each with its icon |
| Options | `show`: `['cpu', 'memory', 'temperature']`, any of `cpu`, `memory`, `swap`, `temperature`, `load`, in order. `thresholds`: `{ cpu: [70, 90], memory: [80, 90], temperature: [90, 100] }`, warning and critical (the reference's memory and temperature values). `history`: `60` samples kept for the dropdown's graphs, or an object of signals of arrays that replace them (below). `history_label`: the graphs' caption, default "Since the bar started" |
| Classes | Per part (`.cpu`, `.memory`, ...): `.warning`, `.critical` past its thresholds; the widget takes the worst |
| Actions | Click: the dropdown |
| Dropdown | `system`: host name and uptime; "CPU": total, load averages, a bar per core (feed `details`), a graph of the last `history` samples; "Temperature": the sensor and a graph, then every hwmon sensor; "Fans" when any report; "Memory" and "Swap": used of total as `w.progress` with the thresholds as marks; "Disks": a bar per mount (every 30 s) |
| Needs | `svc.system` (always available). `temperature` is left out when it's `NaN` |
| Icons | `cpu`, `memory`, `swap`, `temperature`, `fan`, `disk` |

History is kept by the widget from when it's built, not by the dropdown, so a graph opens full:
`bar.history` is created per mount and handed to the dropdown. Sampling follows
`services.system.interval`.

**Outside history.** `history` also takes an object keyed `cpu`, `memory`, `swap`, `temperature`
or `load`, each a signal of an array of numbers, oldest first. A key given replaces that graph's
data and the widget stops sampling it; keys left out keep the built-in sampling. The widget never
knows where the data comes from: Prometheus, a file, a custom service. A `bar.poll` passed here
runs only while the dropdown shows its graph, since it's read only there:

```js
const range = query => bar.poll('1m', async () => {
    const end = Date.now() / 1000;
    const r = await bar.http.get('http://prometheus:9090/api/v1/query_range',
        { query: { query, start: end - 1800, end, step: 60 } });
    return r.json.data.result[0]?.values.map(([, v]) => Number(v)) ?? [];
}, { init: [] });

w.system({
    history: {
        cpu: range('100 - avg(rate(node_cpu_seconds_total{mode="idle"}[1m])) * 100'),
        temperature: range('node_hwmon_temp_celsius{chip=~".*k10temp.*",sensor="temp1"}'),
    },
    history_label: 'Last 30 minutes',
})
```

### `w.brightness`

| | |
| --- | --- |
| Shows | The brightness icon for the level, and the percent |
| Options | `display`: `'own'` (default), the display matched to this bar's output, else the primary; `'primary'`, `svc.brightness.level`; or a display `id`. `scroll_step`: `5`. `percent`: `true`. `presets`: `[10, 25, 50, 75, 100]` (the reference's) |
| Classes | `.backlight`, `.ddc` |
| Actions | Click: the dropdown. Scroll: change by `scroll_step`; writes are coalesced by the service |
| Dropdown | `brightness`: per display (`hold('live')`: DDC/CI read every 2 s while open), its name and kind, a slider between dim and bright icons, and the presets as buttons. One display shows just its row |
| Needs | `svc.brightness` available |
| Icons | `bar.icon.brightness(level)`: `brightness_low`, `brightness_medium`, `brightness_high` |

## Panels

### `w.quick_settings`

| | |
| --- | --- |
| Shows | A gear |
| Options | `tiles`: the rows in order, names or custom tiles. Default `['wifi', 'bluetooth', 'dnd', 'stay_awake', 'power_profile', 'volume', 'brightness']` |
| Classes | `.open` as any anchor |
| Actions | Click: the panel |
| Dropdown | `quick_settings`: toggle tiles in a two-column grid, then full-width rows. Toggle tile: icon, title, subtitle (the network, the connected device, "Only critical"), lit while on; a click toggles; a chevron unfolds its details under the row and folds any other (`wifi` → `bar.dropdowns.network`, `bluetooth` → `.bluetooth`). `power_profile`: segments, the current lit, "held" when degraded. `volume` and `brightness`: a slider each, the chevron unfolding the mixer or the per-display brightness. Tiles whose service or capability is missing are left out |
| Needs | nothing itself |
| Icons | `settings`, `chevron_down`; the tiles' own |

A custom tile is a plain object, so a theme switcher or a Home Assistant light (the reference's
theme row) fits without new API:

```js
w.quick_settings({ tiles: [...bar.defaults.quick_settings_tiles, {
    name: 'desk_light', icon: bar.icon.lightbulb, title: 'Desk light',
    subtitle: () => ha.lights.get().find(l => l.id === 'light.desk')?.on ? 'On' : 'Off',
    active: () => ha.lights.get().find(l => l.id === 'light.desk')?.on ?? false,
    on_toggle: () => ha.toggle('light.desk'),
    details: null,                 // or a dropdown-content function, unfolded under the tile
    wide: false,                   // true: a full-width row instead of a grid cell
}] })
```

`bar.defaults.quick_settings_tiles` is the default list, so a config adds to it rather than
repeating it.

### `w.notifications`

| | |
| --- | --- |
| Shows | A bell; a badge with the count (99+ past 99) while there are notifications; a crossed bell in Do Not Disturb |
| Options | `badge`: `true`. `panel`: `['swaync-client', '-t', '-sw']`, the click's command |
| Classes | `.unread` (count above 0), `.dnd`, `.new` for 400 ms when the count rises, for a CSS bounce (the reference's badge pop) |
| Actions | Click: swaync's panel. Right click: toggle Do Not Disturb. The tooltip: "3 notifications · Do Not Disturb · right-click to turn it off" |
| Dropdown | None: the history is swaync's panel |
| Needs | `svc.swaync` available: swaync's bus name is owned |
| Icons | `bell`, `bell_unread`, `bell_off` |

`svc.swaync` is a JS service shipped in the binary ([services.md](services.md#not-services)),
shared by the bell and the quick-settings `dnd` tile.

## Diagnostics

### `w.errors`

| | |
| --- | --- |
| Shows | `alert` and, with more than one, the count of errors Lunebar caught (`bar.errors`); builds nothing while there are none. Tooltip: the newest message |
| Options | none besides the common props |
| Classes | `.warning` while only stalls are listed |
| Actions | Click: the dropdown |
| Dropdown | `errors`: entries newest first with message, `file:line:col`, kind, widget, count and time, a revealer with the stack, "Copy" per entry and "Clear" for runtime entries |
| Needs | nothing |
| Icons | `alert`, `copy`, `chevron_down` |

Added to each bar unless the layout places it or the bar has `errors: false`. Specified in #18,
[diagnostics.md](diagnostics.md#the-error-widget).

## Decided here

- **Twenty-one built-ins**, above (`w.errors` added in #18); power and screenshot menus, column dots and the overview button
  are examples, and the author's home widgets are dogfood (#53).
- **A built-in's default `name` is its type**, so IPC and `collapse` work with no `name`.
- **Right-click dropdowns**: `w.dropdown(content, { button: 'right' })`, needed by the taskbar's app menu.
- **Service additions** for parity, in [services.md](services.md): a link's `gateway`, `dns` and
  `hw_address`; a tray item's `menu_only`; `svc.swaync`. **API addition** in [api.md](api.md):
  `bar.apps.lookup(app_id)` for the app menu's name, "New window" and desktop actions; and
  `bar.defaults` for built-ins' default lists.
- **Not v1**: the reference's key navigation and in-dropdown Wi-Fi password (#70), cava, and GPU and
  process stats ([services.md](services.md#svcsystem-proc-and-sys-44) has them as later).
