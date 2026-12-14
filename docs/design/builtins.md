# Built-in widgets

The standard widgets (R6), written in JS against the public API and embedded in the binary. The
parity reference is the author's Quickshell bar. Services are in [services.md](services.md),
primitives in [widgets.md](widgets.md).

## Decisions

- Twenty-three built-ins (below). A screenshot menu, Niri column dots and the overview button are
  examples; GitHub, Home Assistant and the like are dogfood custom widgets (#53). Weather started
  as one (#233) and became a built-in: it needs no account or key, and every desktop wants it.
  The power menu became one too (#239): logind's actions are `svc.power`'s anyway. Both are in
  the default bar: nothing else there locks or logs out, and the forecast needs no setup, though
  it asks Open-Meteo, and Nominatim for a GeoClue fix's name, with the location.
- **Examples** are folders in `examples/` that a user copies into the config folder: a module
  importing only `'lunebar'`, type-checked and tested in `tests/js/` like the built-ins. **They
  ship no CSS** (#274): like the built-ins, their look is roles, tones, emphasis, variants, sizes
  and surfaces, so a theme needs no selector aimed at an example; the one brand-colour rule in
  `examples/stocks/stocks.css` (Yahoo's purple) is the documented exception. They show what the
  API makes easy, so they stay short and use it wherever it can: the screenshot menu
  (`examples/screenshot/`, for Sway) is one `w.define` whose shot is a `bar.action` running grim
  and slurp through `bar.exec`, with `pick` finding the focused window, its tiles toned by their
  mode. The stock watchlist (`examples/stocks/`) is a `bar.poll` of Yahoo Finance's spark API
  through `bar.http`, a quote at a time on the bar (tinted by its change) and a row per stock in
  its dropdown, each opening onto a `w.graph` against the previous close and a `w.progress`
  across the day's range.
- **Written in the public API:** each is a `w.define` in `js/lunebar/builtins/`, and a file there
  imports only `../index.js` (what config code imports as `'lunebar'`) and other built-in files;
  `tests/builtin_imports.rs` fails on any other import. What a built-in needs and the API lacks
  is added to the API. The built-ins load after the rest of the API and join `w` then (index.js).
  `bar.dropdowns` wraps their contents with option checks, beside index.js
  (`builtin_dropdowns.js`).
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
- **Classes carry state, tones and emphasis the look** (#269): a built-in's look is `tone`
  (thresholds through `bar.tone`), `emphasis` and the one `selected` state, never a colour class;
  its state classes stay as hooks for a user's own CSS.
- **`format` options are functions**; the clock alone uses strftime.
- **Scrolling** moves one `scroll_step` per notch; `up`/`right` raise.
- **Dropdowns are exported** as `bar.dropdowns.<name>(options)` for reuse. Costly data runs only
  while an open dropdown reads it.
- **Subscriptions follow being built, not shown.**
- **Tooltips** say what's shown in full and what other buttons do; `tooltip: null` removes them.
- **Text entry only where `bar.caps.entry_keys` holds** (#70): the Wi-Fi password. No other key
  handling.
- Not v1: key navigation, cava, GPU and process stats.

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
| `w.system` | CPU, memory, temperature | `svc.system` | `system` |
| `w.brightness` | Display brightness | `svc.brightness` | `brightness` |
| `w.stay_awake` | Idle inhibit | `svc.power` | |
| `w.quick_settings` | A gear | | `quick_settings` |
| `w.notifications` | Unread count and DND | `svc.notifications` | `notifications` (swaync: its own panel) |
| `w.errors` | Caught errors | | `errors` |

`bar.default_config`:

```js
bars: { main: {
    left:   [w.workspaces(), w.taskbar(), w.focused_window()],
    center: [w.clock(), w.weather()],
    right:  [w.tray(),
             w.group([w.volume(), w.brightness()]),
             w.network(),
             w.group([w.stay_awake(), w.power_profile(), w.battery(), w.peripherals()]),
             w.notifications(), w.power_menu()],
    collapse: ['focused_window', 'taskbar'],
} }
```

## Compositor

### `w.workspaces`

- **Shows:** a button per workspace on the bar's output, by index, labelled with its name or index.
- **Options:** `output` (`'own'`, `'all'`); `format` (`ws => string`, given the live workspace:
  `ws => ws.name.get() ?? '•'`); `apps` (`false`; window
  icons after the label); `scroll` (`true`).
- **Classes** per button: `selected`, `.focused`, `.urgent`, `.empty` (needs `caps.windows` and
  known `window.workspace`); the active and urgent ones speak up, the rest read
  `emphasis: 'dim'`.
- **Actions:** click focuses; scroll moves to the next/previous on this output, stopping at ends.
- Buttons keep identity by `id`, so CSS transitions on the `selected` state run.

### `w.focused_window`

- **Shows:** the focused window's app icon and title; hidden with no focus.
- **Options:** `max_chars` (50), `icon` (`true`), `format` (`win => string`, given the live
  window: `win => win.app_id.get()`), `output` (`'any'` or `'own'`).
- **Classes:** `.floating`, `.fullscreen`. **Actions:** middle click closes; tooltip is the title.

### `w.taskbar`

- **Shows:** an icon per app (grouped by `app_id`, first-appearance order); hidden when empty.
- **Options:** `group` (`true`; `false` = one per window), `filter` (`'all'`, `'output'`,
  `'workspace'`).
- **Classes:** `.focused`, `.urgent`, `.open`.
- **Actions:** click focuses the app or cycles its windows; right click opens `app_menu`.
- **`app_menu`:** name and window count; each window (title, workspace; click focuses; "bring here"
  with `move_windows`; × closes); "New window" and desktop actions (`bar.apps.lookup`); "Close all".
  Closes when the app's last window goes. Not openable by name over IPC. Laid out as a header, then
  the windows and the actions each in a `w.section`; titles are cut with "…"; each window is a
  `w.item`, the focused one the one `selected` state with a strong title (the others dim), its
  workspace a chip (accent where it is here); × and "bring here" stay quiet; "Close all" reads
  danger.
- **Icons:** `close`, `bring_here`, `new_window`.

### `w.urgent`

Alert icon plus icons of unfocused urgent windows anywhere; hidden when none. Click focuses the
first; tooltip lists titles. Class `.urgent`.

### `w.keyboard_layout`

Current layout, shortened (`format`, default the language's first two letters; `names` overrides;
`icon: false`). Click: next; scroll: next/previous. Hidden with one layout. Icon `keyboard`.

### `w.mode`

The Sway mode or Hyprland submap (`format`); class `.mode_<name>`; hidden in the default mode.

## Tray

### `w.tray`

- **Shows:** an icon per item, in registration order, on a soft panel pill; hidden when empty.
- **Options:** `hidden` (ids, `sni_id`s, titles or RegExps), `passive` (`true`), `source`.
- **Classes:** `.attention`, `.passive`, `.open` as hooks; an item needing attention reads
  `tone: 'accent'` tinted, a passive one faint.
- **Actions:** click `activate()` (the menu for `menu_only` items or when it resolves `false`);
  right click
  the menu; middle click `secondary_activate()`; scroll `scroll(dir)`.
- **Menu:** the dbusmenu drawn in the bar's style in a dropdown classed `tray`: app icon and title,
  entries with icons, check/radio marks (the accent) and separators; submenus open in place with a
  Back row.
  Read on open. `GtkPopoverMenu` was rejected (no icons beside labels, a GAction per entry).

## Time

### `w.clock`

- **Shows:** `'%a %d %b  %H:%M'` by default. **Options:** `format` (GLib strftime),
  `tooltip_format` (`'%A %d %B %Y'`), `timezone`, `calendar` (`{ week_numbers, seconds,
  first_weekday }`, or `false` for none).
- **`calendar`:** as the reference's: a `w.header` (calendar icon, weekday over the date, the ISO
  week as a quiet detail at its end); a "Now" section, the time as a `w.display` with its seconds
  `w.display({ size: 'sm', emphasis: 'muted' })` (none with `seconds: false`) and the day of the
  year as a `w.detail`; a `w.section` without a title holding the month between arrows, "Today"
  while another month shows, and the month. Scrolling changes month; no keyboard shortcuts. Also
  `bar.dropdowns.calendar`.
- **The month is an 8-column `w.grid` of `w.each` cells** (7 with `week_numbers: false`), two-letter
  weekday headings, the weeks the month needs (up to six; a trailing week of only other months'
  days is dropped), keyed
  by position, so changing month rebuilds nothing. The cells are plain controls sized by
  `min_width`/`min_height`; today is the one `selected` state with `tone: 'accent',
  variant: 'filled'` and `emphasis: 'strong'`, weekends and the heading read dim, other months'
  days and the week numbers (`.week`, ISO, of the row's Thursday) faint; `.today`, `.other`,
  `.weekend` and `.week` stay as hooks. Two clocks on one bar need distinct `name`s, as any two
  dropdowns do. No `GtkCalendar`: it can't be styled per day nor hold extra content (#48).
- **First weekday:** `first_weekday` (1 Monday ... 7 Sunday), else the locale's. QuickJS has no
  `Intl` and GLib no call for it, and glibc's `nl_langinfo(_NL_TIME_FIRST_WEEKDAY)` needs `unsafe`
  and a constant the `libc` crate lacks; so the clock runs `locale week-1stday first_weekday` once
  when built, Monday until it answers or if it fails.
- Ticks on the minute, or the second when the format shows seconds (`%S`, `%T`, `%r`, `%s`, `%c`),
  via `bar.poll(..., { align: true })`. The calendar ticks only while open.

### `w.weather`

- **Shows:** the condition's icon (night variant between sunset and sunrise, on a minute clock,
  not the next fetch) and the temperature, `8°C`. The icon reads the condition's meaning as a
  `tone` (storms danger, a clear day's sun warning, rain, snow and a clear night info; cloud and
  fog dim); `.clear`, `.cloudy`, `.fog`, `.rain`, `.snow`, `.storm` and `.night` stay as hooks.
  `status:` gives `.pending`, `.stale` and
  `.failed`, the `alert` icon and "—" with no data after a failure. Tooltip:
  `Berlin, State of Berlin: Light rain, 8°C, feels like 4°` over the rain outlook.
- **Options:** `location` (a place name, geocoded once, or `{ latitude, longitude, name }`;
  default `svc.location`, hidden while it knows none), `units` (`'metric'`, `'imperial'`; default
  the locale's measurement system, `locale measurement`, so travel doesn't flip it), `refresh`
  (`'10m'`), `api` (the endpoints, for a self-hosted Open-Meteo).
- **Data: Open-Meteo** (#233): no key, free for non-commercial use (CC BY 4.0; the dropdown
  credits it), one request per refresh with current, hourly, 15-minute and daily fields in the
  place's time zone. wttr.in was rejected (one volunteer host, 3-hourly slots, strings). The
  forecast follows `svc.location` only past 3 km. A GeoClue fix is named through OpenStreetMap's
  Nominatim `reverse` once per move; a time-zone guess, or a failed lookup, by the zone's city.
- **One forecast per call, shared by every bar:** `w.weather`'s `setup` makes it, and each bar's
  `render` shows it (#237).
- **`weather` dropdown** (also `bar.dropdowns.weather`, with its own forecast while open): a
  header (the place, "Updated 4 min ago", " · from your time zone" for a time-zone
  guess, and a "Try again" button only while the last update failed); "Now" (icon, temperature,
  condition, feels like, and when rain starts or stops in the next six hours from 15-minute
  amounts); four tiles (humidity, wind with gusts, the day's highest UV index, the next sunrise or
  sunset); six hourly tiles across midnight with their chance of rain; three days, each with its
  condition and rain or snow total (`Light showers · 12 mm`), low, high and highest chance.
- **Icons** are embedded MDI weather icons (`bar.icon.weather_*`, `humidity`, `wind`, `uv`,
  `sunrise`, `sunset`, `umbrella` for a chance of rain, `refresh`), conditions picked from one WMO
  code table in the file, so no font is needed; the glyph style ([icons.md](icons.md)) shows their
  Nerd Font glyphs. Each icon means one thing: the condition shows once, in "Now", not in the
  header too.

## Audio, network, Bluetooth

### `w.volume`

- **Shows:** the output level as icon and percent; the mic beside it per `mic`.
- **Options:** `scroll_step` (5), `mic` (`'recording'`: only while an app records; `true`;
  `false`), `percent` (`true`), `streams`, `inputs`, `source`.
- **Classes:** `.mic_muted` and `.recording` as hooks; parts `.output` and `.mic`, each a
  `w.meter` (its percent is `.value`, which keeps room for "100%"). A muted part reads
  `emphasis: 'muted'`; the mic reads `tone: 'danger'` while an app records.
- **Actions:** click opens the mixer; middle click mutes the part clicked; scroll changes it.
- **`mixer`:** an output row (mute chip, name over slider, percent, a chevron that turns down
  unfolding the details); "Play on" with sinks and ports; "Input" (tone `info`) and its sources;
  "Applications" (tone `warning`), a row per stream.
  Sliders reach `max_volume`. Each device row shows the check (default), then its kind (`.kind`),
  then its name; the default device and the port in use are the one `selected` state.
- **Kind:** from the device's `icon` (`audio-headphones-bluetooth`), else its `form_factor`, else
  the active port's `kind`; `hdmi`, `tv` and displays show `tv`; unknown shows a blank. The bar's
  icon and the output row's chip stay the level icon: the kind goes only in the device rows
  (#149, decided against replacing the level).
- **Icons:** `bar.icon.volume(level, muted)`; `mic`, `mic_muted`; kinds `headphones`, `headset`,
  `speaker`, `tv`, `mic`.

### `w.network`

- **Shows:** an icon for Wi-Fi strength, Ethernet, offline or Wi-Fi off; a VPN swaps in the lock
  variant. The name with `label: true`, always in the tooltip.
- **Options:** `label` (`false`), `max_chars` (20), `format` (`link => string`), `editor`
  (`['nm-connection-editor']`, `null` drops the button), `source`.
- **Classes:** `.wifi`, `.ethernet`, `.vpn`, `.disconnected`, `.connecting`, `.limited`, `.off`
  as hooks; offline reads `emphasis: 'muted'`, a connection short of the internet cautions in the
  icon (`tone: 'warning'`).
- **`network`:** a header with the connection and a Wi-Fi switch, then parts each exported with
  `{ source }`:
  - `network_connection`: addresses, gateway, DNS, MAC, live rates (down cool, up green); hidden
    offline.
  - `vpn_profiles`: a switch per VPN; one at a time unless `{ exclusive: false }`; a failed switch
    goes back; no re-flip while connecting.
  - `wifi_networks`: connected first (the one `selected` state, "Connected", tick), then saved
    (bookmark), then
    others (dimmer, lock when secured), by strength. Click joins saved or open networks with a
    spinner and the failure reason under the row. A click on a new WPA2/WPA3 network unfolds a
    password entry under it (folded while it connects, back and emptied on failure) where
    `entry_keys` holds; elsewhere, and for WEP and enterprise, it says "use the editor" (#70).
    Saved ones have a forget button (×) beside the row.
  - The "Network settings" button.
- **Icons:** `bar.icon.wifi(strength, { lock })`, `ethernet`, `ethernet_lock`, `network_offline`,
  `lock`, `saved`, `check`, `settings`.

### `w.bluetooth`

- **Shows:** the Bluetooth icon and, with more than one, the connected count.
- **Options:** `when_off` (`'show'` or `'hide'`), `count` (`true`), `manager`
  (`['blueman-manager']`, `null` drops it).
- **Classes:** `.off`, `.connected`. **Actions:** click opens; middle click toggles power.
- **`bluetooth`:** power switch; "Paired" (kind icon, name, battery, spinner while `busy`, tick
  while connected; click connects or disconnects; errors under the row); "Scan" holds discovery and
  lists new devices (click pairs and connects); the manager button.
- **Icons:** `bluetooth`, `bluetooth_off`, `bluetooth_connected`; kinds `headphones`, `headset`,
  `speaker`, `mouse`, `keyboard`, `gamepad`, `phone`.

## Power

### `w.battery`

- **Shows:** the laptop battery's icon and percent; no dropdown (the tooltip has details).
- **Options:** `warning` (20), `critical` (10), `percent` (`true`), `format`, `source`.
- **Tone:** the icon reads `success` on AC (charging or not), else `bar.tone` of the level (the
  `critical` option is the `danger` tone), low only on battery; `.plugged` stays as a hook. A
  `w.meter` (`.meter`, percent `.value`, which keeps room for "100%").
- **Tooltip:** "Battery 54% · 2 h 10 min left · 9.5 W", "· full in 40 min", "Battery full".
- **Icons:** `bar.icon.battery(percent, { charging })`, `battery_alert`, `battery_unknown`.

### `w.peripherals`

- **Shows:** one fixed `devices` icon while any non-laptop battery is listed.
- **Options:** `warning`, `critical`, `source`.
- **Tone:** the icon reads `bar.tone` of the lowest level that isn't charging (not counting
  charging devices), or `success` while any device charges (a low device still shows low). A
  `w.meter` of the lowest level, with `format: false`.
- **Tooltip:** a line per device. **`peripherals`:** a `w.section`, a row per device: kind icon
  (toned by the same rule), model, level.

### `w.power_profile`

- **Shows:** the profile's icon and short name (Saver, Bal, Perf), fixed width.
- **Options:** `label` (`true`), `names`, `source`.
- **Classes:** `.power-saver`, `.balanced`, `.performance`, `.degraded`; the icon reads the
  profile's meaning as a `tone` (saving green, balanced cool, performance danger), caution while
  the daemon holds one back.
- **Actions:** click cycles; scroll moves toward saver or performance. No dropdown;
  `bar.dropdowns.power_profiles` is the picker for panels, a `w.choices` classed
  `.power_profiles`.

### `w.power_menu`

- **Shows:** a power icon; the tooltip names the user and host and says how long it's been up.
- **Dropdown** (`bar.dropdowns.power_menu`, `.power_actions`): a header with the user's full name
  (GECOS, else the login), the host and an `up 3d 4h` detail (`/proc/uptime`, each minute while
  the button is built), then **Session** (Lock, Suspend) and **System** (Log out, Restart, Shut
  down). Each row: an icon chip, the name and a one-line hint; busy while its action runs, its
  failure under it. A row that runs closes the dropdown once its action has started.
- **Confirmation:** Log out, Restart and Shut down run on a second click within 3 s
  (`bar.arming`): the first arms the row (the one `armed` state: the row takes the danger wash,
  the hint reads "Click again to restart", a draining line in the danger tone under it); arming
  another disarms the first; closing disarms all.
- **Actions:** `svc.power.lock()`, `suspend()`, `reboot()`, `power_off()`; Log out is
  `svc.compositor.quit()`. A row is hidden unless `svc.power.can` allows it (Lock: while logind
  runs; Log out: `bar.caps.quit`).
- **Options:** `commands: { logout: ['hyprshutdown'] }` runs a command (detached) in place of an
  action's own (`lock`, `suspend`, `logout`, `reboot`, `power_off`), and shows its row whatever
  `can` or `caps` say; `source` stands in for `svc.power`.
- **Classes:** each row `.power_action` with its key (`.reboot`) and `.armed`.
- No keyboard shortcuts.

### `w.stay_awake`

An open or closed eye; `selected` while on; click toggles `svc.power.stay_awake`. Icons
`stay_awake_on`, `stay_awake_off`. Builds nothing without `bar.caps.stay_awake`; `source` stands
in for `svc.power`. In the default bar, first in the power group.

## Media and system

### `w.media`

- **Shows:** play/pause icon and "title - artist" (`max_chars` 38, `format`, `art: false`); hidden
  with no player.
- **Classes:** `.playing`, `.paused`. **Actions:** click opens; middle click play/pause; scroll
  changes track only with `scroll: true`.
- **`media`:** player chips when several; album art or placeholder; title, artist, album; seek
  slider (when length and `can.seek` allow); shuffle, previous, play/pause, next, loop; the
  player's volume.
- **Icons:** `play`, `pause`, `skip_previous`, `skip_next`, `shuffle`, `repeat`, `repeat_once`,
  `music`.

### `w.system`

- **Shows:** CPU, memory and temperature, each with an icon.
- **Options:** `show` (any of `cpu`, `memory`, `swap`, `temperature`, `load`), `thresholds`
  (`{ cpu: [70, 90], memory: [80, 90], temperature: [90, 100] }`), `history` (60 samples, or an
  object of signals replacing graphs), `history_label`.
- **Classes:** per part and on the widget (worst): `.warning`, `.critical`.
- **`system`:** host and uptime; CPU total, load, per-core bars, graph; temperature and graph,
  every sensor; fans; memory and swap as `w.progress` with marks; disks.
- History is sampled from when the widget is built, so graphs open full. An outside `history`
  signal (Prometheus, a file) is read only while the dropdown shows it:

```js
w.system({ history: { cpu: prom_range('100 - avg(rate(node_cpu_seconds_total{mode="idle"}[1m])) * 100') },
           history_label: 'Last 30 minutes' })
```

### `w.brightness`

- **Shows:** icon and percent. **Options:** `display` (`'own'`, `'primary'` or an id),
  `scroll_step` (5), `percent`.
- **Classes:** `.backlight`, `.ddc`. **Actions:** click opens; scroll changes.
- **`brightness`:** a `w.level` row per display (holds `live`), styled as the mixer's.
- **Icons:** `bar.icon.brightness(level)`.

## Panels

### `w.quick_settings`

- **Shows:** a gear. **Options:** `tiles`, default `bar.defaults.quick_settings_tiles`
  (`['wifi', 'bluetooth', 'dnd', 'stay_awake', 'power_profile', 'volume', 'brightness']`).
- **`quick_settings`:** toggle tiles in a two-column grid (icon, title, subtitle, lit while on; a
  chevron unfolds details and folds others), then full-width rows: power profile segments, volume
  and brightness sliders. Tiles whose service or capability is missing are left out.
- A custom tile is a plain object:

```js
w.quick_settings({ tiles: [...bar.defaults.quick_settings_tiles, {
    name: 'desk_light', icon: bar.icon.lightbulb, title: 'Desk light',
    active: () => ha.entity('light.desk').get()?.state === 'on',
    on_toggle: () => ha.toggle('light.desk'),
    details: null, wide: false,
}] })
```

### `w.notifications`

- **Shows:** a bell with a count badge (99+), or a crossed bell in DND.
- **Options:** `badge` (`true`), `source`.
- **Classes:** `.unread`, `.dnd`, `.new` (400 ms on a rise, for a user-side CSS bounce), and the
  daemon (`.swaync`, ...); the bell reads the accent while unread, quiet in DND.
- **Actions:** click opens Lunebar's centre (its dropdown) where the daemon lists its
  notifications (`can.history`: mako, dunst), else toggles the daemon's panel (`can.panel`:
  swaync); right click toggles DND when `can.dnd`. A missing ability drops its action and its
  tooltip line. The dropdown opens only from the click (`button: 'none'`), so it can defer to
  swaync's panel.
- **`bar.dropdowns.notifications`** (the centre): a header (bell, "Notifications", the count as a
  chip, a DND switch, "Clear all"), then a `w.message` card per notification, newest first: app
  icon, summary, relative time, the body cut to about two lines, a dismiss button. An app with
  more than one gets its name as a caption over its cards (`.grouped`); a lone one shows it on the
  card. The urgency is the card's tone (critical red, low muted), and stays a class. Every card
  has a button per action but `default`; a live notification runs `default` on a click, and once
  it's closed its buttons stay, greyed out, with a tooltip saying the app no longer listens, so a
  card's layout doesn't depend on timing. "No notifications" when empty.
  Reads `history` only while open; reusable in the quick-settings panel (#49).
- **Tooltip:** "3 notifications" or "Do not disturb", then what each button does.
- Hidden while no supported daemon runs. In the default bar after the tray.

## Diagnostics

### `w.errors`

Specified in [diagnostics.md](diagnostics.md#the-error-widget). Shows `alert` and the count when
more than one; `.warning` while only stalls are listed; added to each bar unless placed or
`errors: false`.
