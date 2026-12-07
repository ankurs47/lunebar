# Services

Services are the data and actions behind the standard widgets: audio, network, Bluetooth, battery,
power, media, compositor, system stats, brightness and tray. Built-in services are Rust objects
that push plain values to JavaScript through the bridge ([architecture.md](architecture.md#service-base));
config code sees them as `svc` (exported by 'lunebar'), and built-in widgets read the same
services. The tables below describe each service's fields; the JS layer presents each field as a
reactive signal and each list as a signal of an array ([api.md](api.md#services-in-js)). This file
is the object model: conventions, lifecycle, missing services, what each service exposes, and how
custom services are written in JS (#12). The stack itself is in [language.md](language.md).

## Why built-in services are Rust

Built-in widgets are JavaScript, written against the same API as custom ones. The services under
them are Rust:

- **Reach.** Some sources can't be reached from JS at all: the Wayland protocols of the generic
  backend (ext-workspace, foreign-toplevel, idle-inhibit) and libpulse (#39).
- **Types and a stable surface.** A Rust service is compiled and type-checked, and its field table
  is the contract the JS wrapper and the TypeScript definitions are built from.
- **They outlive the runtime.** A config reload replaces the JS runtime but not the services, so
  they stay connected to their daemons across it ([architecture.md](architecture.md#reload-and-errors)).
- **Cost.** Parsing and filtering daemon traffic in Rust keeps it off the interpreter; JS gets the
  fields widgets read.

JS can still replace any built-in service with its own ([below](#custom-services-in-javascript)).

## Conventions

- **State is fields; actions are methods.** `svc.audio.volume` is a field that notifies on change,
  each field separately, so a widget showing the volume isn't woken when the sink's port list
  changes. Names are `snake_case`. Booleans are plain
  adjectives (`muted`, `connected`, `focused`), not `is_muted`. Collections are plural nouns.
- **Setters are writable fields** (in JS, writable signals: `svc.audio.volume.set(50)`). A write
  sends the request to the daemon;
  the field changes, and notifies, when the daemon confirms (the controlled-input rule in
  [widgets.md](widgets.md)). Writes coalesce: while one is in flight only the newest value waits,
  so dragging a slider over a DDC/CI monitor (about 0.3 s a write) never builds a queue, and a value
  equal to the current or pending one isn't sent. A failed write is logged and the field stays.
  No `set_volume()` methods beside them: one way to write a value.
- **Method names say what they act on** where a bare verb would be ambiguous: devices use
  `connect_device()`, links `deactivate()`.
- **Units.** Levels are percentages from 0 to 100 (numbers, possibly fractional): volume,
  brightness, battery, signal strength, CPU. Durations are seconds, times are Unix seconds, sizes are
  bytes, rates are bytes per second, temperatures are °C.
- **Unknown values.** Strings and objects are `null` when unknown. An unknown number is `NaN` (JS:
  `Number.isNaN(v)`), so a number field always holds a number and arithmetic on it never throws;
  services treat `NaN` as equal to `NaN`, so it doesn't notify repeatedly. Never `0` or `-1` as a
  stand-in.
- **Data, not presentation.** Services don't pick icons from thresholds, colours or formatted
  strings: that's the widget's job, in JS and CSS. The exception is an icon name the source itself
  supplies (BlueZ `Icon`, UPower `icon-name`, an MPRIS or stream's desktop entry), passed through as
  `icon` or `app_id`.
- **Collections are lists of live items** (sinks, devices, players, workspaces). Every item has an
  `id` that never changes, stable for as long as the thing exists and unique in its list (a Pulse
  sink name, a Bluetooth address, a D-Bus path, a compositor's workspace id). Adds and removals
  change the list; an item's own changes notify on that item's fields, so a row updates in place.
  The JS wrapper keeps one item object per `id`, and `w.each` keys rows by `id`. Each service
  documents its order.
- **Small records are plain objects**, frozen, replaced whole when any part changes: `memory`,
  `can`. String lists are string arrays.
- **Current and default.** Where one item matters most there is a property for it (`svc.audio.sink`,
  `svc.media.player`, `svc.compositor.focused_window`, `null` when there is none), plus scalar
  shortcuts for its busiest fields (`svc.audio.volume`, `svc.audio.muted`).
- **Per output.** Items tied to a monitor carry `output` (its connector name, e.g. `DP-1`), so a
  widget filters by it. Each bar knows its own output (#21).

## Methods: sync or async

| Kind | Examples | Returns | On failure |
| --- | --- | --- | --- |
| Writable properties | `volume`, `muted`, `level`, `profile`, `powered`, `wifi_enabled` | At once | Logged; the property simply doesn't change |
| Commands confirmed by a property change | `focus_workspace()`, `play_pause()`, `select()` | At once | Logged |
| Operations whose outcome matters | `connect_device()`, `pair()`, `forget()`, `scan()`, `suspend()` | A Promise (an async host function), resolved when the operation finishes | The Promise rejects with an `Error`: `"<service>: <action>: <reason>"` (`HostError::action_failed`, [architecture.md](architecture.md#calls-that-end-with-their-owner)); with an `AbortError` when its owner goes first |

Async host functions return Promises through the bridge, so config code just writes
`await device.connect_device()`. A service lists them in its field table (`async_methods`,
`async_item_methods`) and runs them in `Service::call_async`; the wrapper calls
`service_call_async` through `abortable`, so the Promise belongs to the owner it was called in. A
call holds its feed for as long as it runs, then the feed lingers as after any reader. Calling a
method whose compositor
capability is missing throws an error naming the capability (`compositor: toggle_overview needs
caps.overview`); widgets check `bar.caps` first.

## Lifecycle

**Decision (#102): work follows demand.** A service does work only while something reads what the
work produces, and stops when nothing does. Readers say what they want by reading it; no reader
names a service's internals.

- **Feeds.** Each service splits its work into feeds: a D-Bus subscription, a poll, a scan. Every
  field (property, list, and the fields of its items) belongs to one feed. A feed runs while any of
  its fields has a subscriber, and the service connects to its daemon while any of its feeds runs.
  The service is one Rust object per process (behind `svc.bluetooth`), made on first access and kept
  across reloads; an unread service never touches D-Bus or the disk.
- **Subscribers are computations.** Reading a field with `.get()` in a widget property, a
  `bar.derive` or a `bar.effect` subscribes that computation ([api.md](api.md#reactivity)), and
  disposing its owner unsubscribes it. A widget therefore subscribes while it is **built**, not
  while it is visible: widgets that hide on their own data (`w.media` with no player, a built-in
  whose service is unavailable) must keep receiving it to come back. `visible: false` and `collapse`
  keep subscriptions; `w.show`, `w.match`, a closed dropdown and an unplugged output drop them.
  So `w.system` on the bar runs the system service's `totals` feed; its dropdown, while open, also
  runs `details` and whatever its `history` signals come from.
- **How the wrapper knows.** Config code never reads the Rust service directly: it reads the JS
  signal wrapped around each field ([api.md](api.md#services-in-js)), and a signal knows its
  subscribers. The wrapper keeps a count per feed and calls the service's `acquire(feed)` and
  `release(feed)`; each service's field table says which feed every field belongs to. Rust-side
  consumers (`hide_on_fullscreen`, IPC) acquire the same way. A runtime that is shut down on reload
  releases everything it acquired, so the feeds linger (below) and the next runtime picks them up
  without a reconnect.
- **Linger.** A feed stops 10 s after its last subscriber goes, not at once, so reopening a dropdown
  or rebuilding a `w.each` row doesn't restart a scan or reconnect. The service disconnects when its
  last feed stops. Per service: `services: { network: { linger: 30 } }`; `0` stops at once.
- **Stopped is not empty.** A stopped feed keeps its last values. When it starts again it shows them
  until a fresh snapshot (`GetAll`, a scan) replaces them, within one round trip. A feed never read
  holds the neutral values (`null`, `NaN`, empty lists).
- **Reads with no subscriber.** `.peek()`, or `.get()` outside a computation (an `on_click`
  handler), returns the current value and starts the feed for one linger period, so a second read
  is fresh. `await field.ready()` resolves with a fresh value: at once when the feed is running and
  has a snapshot, otherwise once the feed has started and fetched one (with a 5 s timeout, rejecting).
- **Writes and methods** on a stopped service connect it first: `volume.set(50)` and
  `device.connect_device()` wait for the connection (5 s timeout), then run, and start the feed of
  the field they change for one linger period so the confirmation arrives.
- **Always on.** Some work must not depend on readers, and runs from first access for the life of
  the process: the compositor backend (`bar.caps`, `hide_on_fullscreen`, the focused output IPC
  targets), the tray host (apps registered with it would lose their items), `svc.power.stay_awake`
  (state, not data: the inhibitor holds while set), and media's `players` feed (choosing "the
  player that most recently started playing" needs the history).
- **Intents are held.** A few things are actions a user asks for, not data a widget reads: reading
  `discovering` mustn't start Bluetooth discovery. Those stay explicit: `svc.bluetooth.hold('discovery')`
  and `svc.brightness.hold('live')` return `{ release() }`, released with the owner they were taken
  in (the dropdown). Everything else is a read.

The bar restarts when the config changes, so services have no reload to survive.

| Service | Feed | Fields | Work while running |
| --- | --- | --- | --- |
| `audio` | `devices` | `available`, `sink`, `source`, `volume`, `muted`, `mic_volume`, `mic_muted`, `sinks`, `sources` | libpulse connection, subscribed to sinks, sources, server |
| | `streams` | `streams`, `recordings` | Subscription to sink inputs and source outputs |
| `network` | `state` | `state`, `connectivity`, `primary`, `links`, `has_wifi`, `wifi_enabled`, `connections` | NetworkManager D-Bus signals |
| | `networks` | `networks` | Wi-Fi scan about every 10 s |
| | `rates` | `rx_rate`, `tx_rate` | Interface counters read each second |
| `bluetooth` | `devices` | `powered`, `devices`, `discovering` | BlueZ object manager signals |
| `battery` | `battery` | every field | Proxies for UPower, its display device and each device |
| `power` | `power` | `profile`, `profiles`, `degraded`, `can` | A power-profiles-daemon proxy; logind's `Can*` (#60) |
| `media` | `players` (always on) | `players`, `player` and their fields | MPRIS name watching and `PropertiesChanged` |
| | `position` | `position` | Position read each second while playing, plus on `Seeked` |
| `system` | `totals` | `cpu`, `memory`, `swap`, `load`, `temperature`, `uptime` | `/proc` read every `interval` |
| | `details` | `cores`, `sensors`, `fans`, `disks` | Read with the totals; disks every 30 s |
| `brightness` | `levels` | `level`, `displays` | Backlight udev events (1–2 s poll fallback); DDC/CI read every 30 s |
| `tray` | always on | `items` | StatusNotifierHost (and watcher) |
| `compositor` | always on | every field | Compositor IPC or Wayland protocols |

| Hold (intent) | While held |
| --- | --- |
| `svc.bluetooth.hold('discovery')` | Bluetooth discovery runs; `discovering` is `true` |
| `svc.brightness.hold('live')` | DDC/CI read every 2 s instead of every 30 s |

`available` belongs to no feed: it comes from watching the daemon's bus name (or udev), which costs
nothing and starts with the service object. The exceptions: `svc.audio`, whose server has no bus
name, so its `available` belongs to `devices`; and `svc.battery`, whose `available` is a property
of UPower's display device, so it belongs to `battery`.

**D-Bus services** use gio's proxies (`src/dbus.rs`) with `DO_NOT_AUTO_START`, so the bar never
starts a daemon; a proxy follows its name's owner, and its owner coming or going refreshes the
service like a property change. Calls time out after 5 s.

A touch (a read outside any computation, a write, a method) runs its feed for the linger period
and at least 5 s, so a write's confirmation arrives even with `linger: 0`, and readers coming and
going meanwhile don't cut it short.

**Events.** Most of what a bar shows is state, the latest value, and a change to it is a signal
update: a device connecting is `connected` turning `true`, which an effect can watch. Events are
for what state can't hold: something that happened without leaving a value behind. A service
declares its events, each belonging to a feed like a field, and `svc.<name>.on(event, fn)`
subscribes. The handler belongs to the owner it was registered in (a widget, a dropdown, an effect,
the config root) and counts as a subscriber to the event's feed, so a service runs while a handler
listens, and the handler goes when its owner does; `on` also returns a function that removes it.
Handlers get one argument, a frozen plain object. Events aren't kept: a handler registered later
doesn't see earlier ones.

| Service | Event | Feed | Payload |
| --- | --- | --- | --- |
| `media` | `seeked` | `players` | `{ player, position }`: a player jumped, which the once-a-second `position` read would show late or miss |

`seeked` is the only built-in event in v1. Others are added when a widget needs something state
can't express.

Custom services declare events on a feed ([api.md](api.md#services-in-js)). Rust services declare
theirs in the field table and push them as deliveries, which the wrapper turns into `on`
subscriptions.

**Seeing what runs.** `lunebar msg services` ([ipc.md](ipc.md)) lists each started service with its feeds:
whether each is running or lingering, how many subscribers it has and, with `--verbose`, which
owners they are (`bar main / w.system dropdown`, `init.js:42 effect`), plus held intents and event
handlers. It answers "why is this polling?" without a debugger.

## Missing services and errors

Every service has an `available` property: `false` when what it needs isn't there (no BlueZ daemon
or adapter, no laptop battery, no NetworkManager, no backlight or DDC/CI monitor). While
unavailable, the other properties hold neutral values: lists are empty, strings and objects `null`,
numbers `NaN`, booleans `false`. Methods throw `"bluetooth: unavailable"`. Availability is live:
services watch the D-Bus name owner (and udev for devices), so starting `bluetoothd` later flips
`available` to `true`. Built-in widgets hide while their service is unavailable.

Where a service combines sources, a missing optional source leaves just its properties neutral:
without power-profiles-daemon, `svc.power.profiles` is empty and `profile` is `null`, while the
logind actions still work.

`available` differs from `bar.caps`: capabilities describe the compositor backend and are fixed at
startup; availability describes system daemons and devices and can change at any time.
`svc.compositor` is always available (the generic backend is the fallback) and uses `bar.caps` for
its features; a field the backend can't fill is `null` or `NaN`.

A service that loses its daemon mid-session (NetworkManager restarted) goes unavailable and
reconnects when the name reappears; the error is logged once, not per update.

## Options

Service options sit in the config under `services` and are applied when each service starts:

```js
export default {
  bars: [ /* ... */ ],
  services: {
    audio:      { max_volume: 150 },                 // default 100
    media:      { ignore: [/^playerctld/] },         // bus names
    brightness: { ddc: true, min: 1 },               // min keeps the panel from going black
    system:     { interval: 2, temperature: { chip: 'k10temp', label: 'Tctl' } },
  },
};
```

## Per service

Methods are listed with their kind: **w** writable property, **s** command (returns at once),
**a** async (returns a Promise).

### `svc.audio`: libpulse (#39)

libpulse on GLib's main loop, so pipewire-pulse and PulseAudio both serve it. The `devices` feed
keeps one connection open and follows the server, sinks and sources; `streams` adds the apps'
streams to the subscription. A lost server empties the lists, turns `available` false, is logged
once and is retried every 2 s.

| Property | Type | Notes |
| --- | --- | --- |
| `available` | boolean | The audio server answers. Feed `devices`: Pulse has no bus name to watch, so knowing needs the connection |
| `sink`, `source` | device or null | Default output and input if listed, else the first listed; null with none (a desktop with every mic jack empty) |
| `volume`, `muted` | number, boolean | **w**. Shortcuts for the default sink |
| `mic_volume`, `mic_muted` | number, boolean | **w**. Shortcuts for the default source |
| `sinks`, `sources` | list of devices | Ordered by name. Monitor sources left out, and devices whose ports say nothing is plugged in; a port that can't tell (optical, a laptop's built-in mic) counts only on the server's default, which pipewire-pulse names even with every jack empty |
| `streams` | list of streams | Apps playing, for a mixer |
| `recordings` | list of streams | Apps recording, for a microphone-in-use indicator. Recordings of monitor sources (level meters, visualisers) left out |
| `max_volume` | number | `services.audio.max_volume`, the highest level a write sets, for sliders and scrolling. No feed |

Device: `id` (Pulse name), `name` (description), `short_name` (the server's nickname, PipeWire's
`node.nick`: "LG HDR 4K" where `name` is the whole controller and profile; else `name`), `icon`, `volume` (**w**; the loudest channel, as
pavucontrol shows it; a write scales every channel, keeping the balance), `muted` (**w**),
`default`, `ports` (list of `{ id, name, available }`), `port` (active port id, **w**).
Stream: `id` (Pulse index, a number), `app` (application name), `app_id` (for `w.icon`: the
portal's app id, else `application.id`, the icon name or the binary), `title` (media name),
`volume` (**w**, `NaN` for a stream without one), `muted` (**w**), `device` (sink or source id).

| Method | Kind |
| --- | --- |
| `device.make_default()` | s |
| `stream.move_to(device_id)` | s |

Volume is clamped to `max_volume`.

### `svc.network`: NetworkManager (#41)

| Property | Type | Notes |
| --- | --- | --- |
| `available` | boolean | NetworkManager on the system bus |
| `state` | string | `"connected"`, `"connecting"`, `"disconnected"`, `"asleep"` |
| `connectivity` | string | `"full"`, `"limited"`, `"portal"`, `"none"`, `"unknown"` |
| `primary` | link or null | The connection carrying the default route |
| `links` | list of links | Active connections, VPNs included; primary first |
| `has_wifi` | boolean | A Wi-Fi device exists |
| `wifi_enabled` | boolean | **w**. The Wi-Fi radio is on |
| `networks` | list of networks | Feed `networks`: scanned while read. Grouped by SSID, hidden SSIDs left out; active first, then by strength |
| `connections` | list of profiles | Saved profiles, for VPN toggles |
| `rx_rate`, `tx_rate` | number | Feed `rates`: counted while read. The primary link's bytes per second |

Link: `id` (active connection path), `kind` (`"wifi"`, `"ethernet"`, `"vpn"` (VPN and WireGuard),
`"other"`), `name` (profile name or SSID), `device` (interface), `strength` (Wi-Fi only, from the
device's active access point, else `NaN`), `addresses` (string array of IPv4 CIDRs), `gateway`
(string or null), `dns` (string array), `hw_address` (the device's MAC, or null). Loopback and
Wi-Fi P2P aren't links.
Network: `id` (SSID), `ssid`, `strength`, `security` (`"open"` (Enhanced Open too), `"wep"`,
`"wpa2"`, `"wpa3"` (WPA2/WPA3 transition too), `"enterprise"`), `band` (`"2.4"`, `"5"`, `"6"`, or
null), `active`, `known` (a saved profile has its SSID). One per SSID: its strongest access point.
Profile: `id` (UUID), `name`, `kind`, `active`.

| Method | Kind |
| --- | --- |
| `svc.network.scan()` | a, resolves when a Wi-Fi device's results are in (15 s at most); at once when NetworkManager refuses because it scanned moments ago |
| `network.join(opts)` | a, resolves once the connection is up (60 s at most). A saved profile is activated; otherwise a new profile is made from the network's security: open needs no `opts`, WPA2 and WPA3 take `{ password }` (typed passwords wait for #70, but `bar.secret` works), WEP and enterprise reject with "needs the connection editor". Rejects with the reason: "needs a password", "couldn't connect", "timed out". The password goes to NetworkManager over D-Bus, never on a command line |
| `link.deactivate()`, `profile.deactivate()` | a |
| `profile.activate()` | a, resolves once up |

Implementation (#41): gio proxies for NetworkManager and its settings; every change rebuilds a model
of the objects' cached properties, which says which devices, active connections, IPv4 configs,
access points (every one while `networks` runs, else only the active ones) and profiles to follow.
`networks` also asks for a scan every 10 s; `rates` reads the primary link's
`/sys/class/net/<device>/statistics` each second on the thread pool, starting over when it stops.
Requests made while connecting wait for the first round of objects and profiles (5 s).

### `svc.bluetooth`: BlueZ over D-Bus (#42)

| Property | Type | Notes |
| --- | --- | --- |
| `available` | boolean | bluetoothd running with an adapter (the default one is used) |
| `powered` | boolean | **w** |
| `discovering` | boolean | `true` while `hold('discovery')` (an intent: reading this doesn't start discovery) |
| `devices` | list of devices | Known and discovered; connected first, then paired, then by name. Unnamed devices left out |

Device: `id` (address), `name`, `icon` (BlueZ icon name), `paired`, `trusted` (**w**), `connected`,
`busy` (a connect, disconnect or pair from the bar is in flight), `battery` (percent, or `NaN`).

| Method | Kind |
| --- | --- |
| `device.connect_device()`, `disconnect_device()`, `pair()`, `forget()` | a. `pair` works for devices that need no PIN; PIN entry waits for #70 |

### `svc.battery`: UPower (#40)

| Property | Type | Notes |
| --- | --- | --- |
| `available` | boolean | UPower's display device is a present laptop battery |
| `percent` | number | |
| `state` | string | `"charging"`, `"discharging"`, `"full"`, `"not_charging"`, `"empty"`, `"unknown"` |
| `on_battery` | boolean | Running on battery (AC unplugged) |
| `time_to_empty`, `time_to_full` | number | Seconds; `NaN` when UPower doesn't know |
| `rate` | number | Watts; `NaN` when unknown |
| `devices` | list of batteries | Every present UPower device with a battery but the AC adapter: laptop batteries first, then by kind and name. Listed whenever UPower runs, laptop battery or not, so a desktop's `w.peripherals` shows its mouse |

Battery: `id` (D-Bus path), `name` (model, or `null`), `kind` (UPower's type in snake case:
`"battery"`, `"mouse"`, `"keyboard"`, `"headset"`, `"phone"`, `"gaming_input"`, ...), `percent`,
`state`, `icon` (UPower's icon name).

No methods. Warning thresholds are widget options, not service ones. `available` needs the display
device's properties, so unlike most services it belongs to the `battery` feed. UPower reports an
unknown time or rate as 0; the service makes a zero time `NaN`, and a zero rate `NaN` while
charging or discharging (a full battery's 0 W is real).

### `svc.power`: logind, power-profiles-daemon, idle inhibit (#40, #46, #60)

Built in #40: `available` (a watch on logind's name, from first access), and `profile`,
`profiles`, `degraded` from power-profiles-daemon's `org.freedesktop.UPower.PowerProfiles` in the
`power` feed. `stay_awake` comes with #46; `can` and the logind actions with the power menu (#60),
along with async service methods.

| Property | Type | Notes |
| --- | --- | --- |
| `available` | boolean | logind on the system bus |
| `profile` | string or null | **w**. `"power-saver"`, `"balanced"`, `"performance"`; `null` without power-profiles-daemon |
| `profiles` | string array | Profiles the machine offers, saver to performance; empty without the daemon. A write must name one (any known profile before the first snapshot) |
| `degraded` | string or null | Why performance is degraded (`"lap-detected"`, `"high-operating-temperature"`) |
| `can` | struct | `{ suspend, hibernate, reboot, power_off }` booleans from logind's `Can*` |
| `stay_awake` | boolean | **w**. An idle-inhibit surface; hypridle and swayidle honour it |

| Method | Kind |
| --- | --- |
| `svc.power.lock()` | a. logind `LockSession`; the idle daemon runs the locker |
| `svc.power.suspend()`, `hibernate()`, `reboot()`, `power_off()` | a |

Logging out is compositor-specific: `svc.compositor.quit()`.

### `svc.media`: MPRIS (#43)

| Property | Type | Notes |
| --- | --- | --- |
| `available` | boolean | Always `true` with a session bus; no players means an empty list |
| `players` | list of players | Stopped players with no track and `ignore`d bus names left out; in order of appearance |
| `player` | player or null | The current one: the player picked with `select` if still there, else the one that most recently started playing, else the last |
| `position` | number | Feed `position`: read each second while read and playing. The current player's position in seconds, `NaN` when unknown |

Player: `id` (bus name), `name` (identity), `app_id` (desktop entry), `status` (`"playing"`,
`"paused"`, `"stopped"`), `title`, `artist` (artists joined with ", "), `album`, `art_url`,
`length` (seconds), `can` (`{ play, pause, next, previous, seek }`), `shuffle` (**w**) and `loop`
(**w**, `"none"`, `"track"`, `"playlist"`), both `null` when the player doesn't support them,
`volume` (**w**).

| Method | Kind |
| --- | --- |
| `svc.media.select(id)` | s |
| `svc.media.play_pause()`, `next()`, `previous()` | s. On the current player |
| `player.play_pause()`, `play()`, `pause()`, `stop()`, `next()`, `previous()` | s |
| `player.seek(seconds)` | s. Absolute |

### `svc.compositor`: the compositor backend (R11; #30, #34, #54, #57)

| Property | Type | Notes |
| --- | --- | --- |
| `available` | boolean | Always `true` |
| `name` | string | `"hyprland"`, `"niri"`, `"sway"`, `"generic"`. For running compositor-specific commands (the example screenshot menu); widgets use `bar.caps`, never this |
| `outputs` | list of outputs | In the compositor's order |
| `workspaces` | list of workspaces | By output, then index. Special workspaces (Hyprland scratchpads) left out. Needs `caps.workspaces`; empty otherwise |
| `windows` | list of windows | Needs `caps.windows`; empty otherwise |
| `focused_output`, `focused_workspace`, `focused_window` | item or null | `focused_window` needs `caps.windows` |
| `keyboard_layout` | string or null | Needs `caps.keyboard_layout` |
| `keyboard_layouts` | string array | |
| `mode` | string or null | Sway binding mode or Hyprland submap; `null` for the default. Needs `caps.modes` |
| `overview` | boolean | Niri's overview is open. Needs `caps.overview` |

In JS since #31, except `outputs` and `mode`, which come with the backends that report them (a
bar's own output is its components' `output`).

Output: `id` (connector name), `description` (make, model, serial), `focused`, `scale`.
Workspace: `id` (the compositor's id, as a string), `index` (1-based position on its output),
`name` (`null` when unnamed), `output`, `active` (shown on its output), `focused`, `urgent`.
Window: `id`, `title`, `app_id`, `workspace` (id; `null` on the generic backend), `output`,
`focused`, `urgent` (needs `caps.urgent`), `floating`, `fullscreen` (needs `caps.fullscreen`),
`column` (position in a scrolling layout: Niri, Hyprland's scrolling layout; needs `caps.columns`;
`NaN` otherwise). The full capability table is in [capabilities.md](capabilities.md).

| Method | Kind |
| --- | --- |
| `workspace.focus()`, `svc.compositor.focus_workspace(id)` | s |
| `window.focus()`, `window.close()` | s. Need `caps.windows` |
| `window.move_to(workspace_id)` | s. Needs `caps.move_windows` |
| `svc.compositor.set_keyboard_layout_index(i)`, `next_keyboard_layout()` | s. Need `caps.keyboard_layout` |
| `svc.compositor.toggle_overview()` | s. Needs `caps.overview` |
| `svc.compositor.power_off_monitors()`, `quit()` | s. Need `caps.power_off_monitors`, `caps.quit` |

There is no raw command method: compositor-specific commands run as subprocesses (`niri msg`,
`hyprctl`) or over the compositor's socket from JS.

### `svc.system`: `/proc` and `/sys` (#44)

Totals are read once per `interval` (default 2 s), shared by every reader. History for sparklines
is kept by the widget layer ([widgets.md](widgets.md)).

| Property | Type | Notes |
| --- | --- | --- |
| `available` | boolean | Always `true` on Linux |
| `cpu` | number | Total CPU percent since the last read |
| `cores` | number array | Feed `details`. Per-core percent |
| `memory`, `swap` | struct | `{ total, used, available, percent }` in bytes |
| `load` | number array | 1, 5 and 15 minute load averages |
| `temperature` | number | The configured sensor, else the CPU package sensor (`k10temp` Tctl, `coretemp` Package); `NaN` if none |
| `sensors` | list | Feed `details`. Items: `id` (`"chip/label"`), `chip`, `label`, `celsius`, from hwmon |
| `fans` | list | Feed `details`. Items: `id`, `chip`, `label`, `rpm` |
| `disks` | list | Feed `details`, every 30 s. Items: `id` (mount point), `total`, `used`, `free`, for real filesystems |
| `uptime` | number | Seconds |

No methods. GPU stats and process lists are later.

### `svc.brightness`: backlight and DDC/CI (#45)

| Property | Type | Notes |
| --- | --- | --- |
| `available` | boolean | A backlight or a DDC/CI monitor was found |
| `level` | number | **w**. The primary display: the backlight if there is one, else the first DDC/CI monitor; `NaN` if none |
| `displays` | list of displays | Backlight first. DDC/CI read every 30 s, every 2 s while `hold('live')` |

Display: `id` (`"backlight:<name>"` or `"ddc:<bus>"`), `name` (monitor model or backlight name),
`kind` (`"backlight"`, `"ddc"`), `level` (**w**), `output` (connector, when it can be matched, so a
bar can show its own monitor's brightness).

Writes are coalesced and never go below `min`. Backlight levels are written through logind
`SetBrightness` and followed through udev events with a 1–2 s poll as fallback; DDC/CI through
ddcutil, read every 30 s while read, or every 2 s while `hold('live')`. Changes made with swayosd's keys show up through
these.

### `svc.tray`: StatusNotifierItem (#47)

| Property | Type | Notes |
| --- | --- | --- |
| `available` | boolean | The bar registered as a StatusNotifierHost (it runs the watcher if none exists) |
| `items` | list of items | In order of registration; an app registered twice (by unique and by well-known name) once |

Item: `id` (bus name and path, as the watcher lists it), `sni_id` (SNI's `Id`, the app's own name
for the item: `steam`, `nm-applet`), `title` (its `Title`, else its `sni_id`),
`icon` (a theme icon name or a file path, for `w.icon`), `status` (`"active"`, `"passive"`,
`"attention"`), `tooltip` (plain text: the tooltip's title, then its description without markup),
`has_menu`, `menu_only` (SNI `ItemIsMenu`: a click opens the menu).

| Method | Kind |
| --- | --- |
| `item.activate()` | a. Rejects when the app has no primary action (libappindicator's never do, and never say so); `w.tray` then opens the menu |
| `item.secondary_activate()`, `scroll(dir)` (`'up'`, `'down'`, `'left'`, `'right'`, one step each) | s |
| `item.menu(parent?)` | a. The entries of the dbusmenu, or under the entry `parent`, as plain objects `{ id, label, icon, enabled, separator, toggle ('check', 'radio' or null), checked, submenu, children }`; read after `AboutToShow`, for a dropdown |
| `item.click_menu(entry_id)` | s |

**Always on, from the first access only.** Apps that see a host registered hide their window into
the tray on close (Steam, Discord, Liferea), so the bar must not register unless it shows one:
nothing touches `svc.tray` before a widget (in practice `w.tray`) reads it. From then on the host
stays for the process, so a reload keeps every item.

**Icons are names or files.** An item gives a theme name, a name to look up in a folder of its
own (`IconThemePath`, searched a few levels deep), an absolute path, or only pixels (ARGB32,
big-endian, of several sizes). The service resolves that to a theme name or a file: a name the
theme lacks, beside pixels, is replaced by the pixels; pixels (the smallest at least 48 px, else
the biggest) and a menu entry's `icon-data` are written as PNG files named after their content under
`$XDG_RUNTIME_DIR/lunebar/tray/<pid>/`, a folder per bar so two bars of one user don't remove
each other's; at start a bar removes the folders of bars no longer running. A plain value, so
`w.icon` shows it like any
other; the attention icon replaces the icon while an item needs attention.

**Quirks handled.**

- Registration: a bus name (path `/StatusNotifierItem`), a bare object path (Electron,
  libappindicator: the sender's name), or name and path run together. Registering again re-reads
  the item.
- Items implement `org.kde.StatusNotifierItem` or `org.freedesktop.StatusNotifierItem`; when
  `GetAll` fails as a whole (one bad property), properties are read one at a time.
- Changes come as `NewIcon`, `NewTitle`, `NewStatus`, ... rather than `PropertiesChanged`, so any
  signal from the item's object re-reads all of it, at most every 100 ms (some apps animate their
  icon).
- An item goes when its bus name has had no owner for 500 ms (some flicker), whether or not the
  watcher says so, and when its object stops answering (Electron hides it and keeps the name); a
  timeout doesn't count.
- The watcher waits in line for its name while another runs, uses that one meanwhile (registering
  the host again with each new owner), and takes over when it goes; apps then register again.
- `Activate` is sent with no coordinates (none on Wayland); `SecondaryActivate` falls back to
  Ayatana's `XAyatanaSecondaryActivate`.
- dbusmenu: menu paths `/` and `/NO_DBUSMENU` are none; `opened` and `AboutToShow` go before every
  read, and when the app says the layout will change, the read waits up to 300 ms for its
  `LayoutUpdated`; a submenu whose entries come only when opened is read then; every property is
  optional with the spec's defaults, invisible entries are left out, and mnemonic underscores are
  taken out of labels (`__` is an underscore).

Not handled yet: items that registered with an earlier watcher and never register again (the bar
can't find them without scanning the bus), a menu that changes while it's open (it is read again
when reopened), `ContextMenu` for items without a dbusmenu, and overlay icons.

## Not services

The clock is a built-in widget on a timer; weather and GitHub are JS widgets using HTTP, and
notifications belong to swaync. The bell and the quick-settings Do Not Disturb tile read
`svc.swaync`, a JS service shipped in the binary rather than a Rust one: `available` (swaync's bus
name is owned), `count`, `dnd` (writable), `toggle_panel()`, fed by `swaync-client
--subscribe-waybar` and set with `swaync-client -d`. Anything else is a custom service in JS
(below). Built-in widgets are specified in [builtins.md](builtins.md).

## Custom services in JavaScript

**Goal: writing a custom service is friendly.** Users never touch sockets, D-Bus wire types or
JSON parsers. Two layers make that work:

- **Rust host functions do the plumbing**, through the bridge: HTTP (all methods, timeouts,
  retries, conditional requests, `X-Poll-Interval`), WebSocket (reconnect with backoff, keepalive,
  request/reply matching by an id field), D-Bus (proxies, calls, properties, signals, name
  watching), processes, file watches and secrets. They delegate to whichever library is chosen
  ([architecture.md](architecture.md), "Dependencies") and can switch without changing the JS API.
  Payloads cross to JS as text and become objects through the engine's `JSON.parse`, so users only
  ever see objects.
- **A thin JS layer, embedded in the binary, is the API users write against:** `bar.http`,
  `bar.ws`, `bar.dbus`, `bar.process`, `bar.watch`, `bar.secret`, `bar.poll`, `bar.all`, plus the
  reactive core (`bar.state`, `bar.derive`, `bar.effect`) and `bar.service`, described in
  [api.md](api.md).

**A custom service is a plain JS object of reactive signals and async functions**, made with
`bar.service`, which handles `available`, feeds (work that runs only while its signals are read),
keyed families (a signal per query or entity) and cleanup, by the same rules as the built-in
services ([Lifecycle](#lifecycle)). Built-in widgets are JS too, and the JS layer wraps the Rust
services into the same shape (each field becomes a signal), so widgets read built-in and custom
services alike.

Home Assistant over its WebSocket API, as a user would write it (the API is in
[api.md](api.md#services-in-js)):

```js
// ~/.config/lunebar/services/home-assistant.js
import * as bar from 'lunebar';

const WATCH = ['light.desk', 'light.living_room', 'sensor.washer_time_remaining'];

export default bar.service('home_assistant', ({ available, feed, family }) => {
    let ws = null;

    // The socket is a feed: it's open while anything reads `states` (or a signal derived from
    // it), and closes 10 s after the last reader goes.
    const socket = feed('socket', ({ ready }) => {
        available.set(false);                  // until authenticated
        ws = bar.ws('ws://homeassistant.local:8123/api/websocket', {
            request_id: 'id',                   // ws.request() numbers messages and matches replies
            *on_message(msg, ws) {              // the server speaks first; waits, so a generator
                if (msg.type === 'auth_required')
                    ws.send({ type: 'auth', access_token: yield bar.secret('ha_token') });
                else if (msg.type === 'auth_ok') {
                    // Subscribe first, then snapshot: nothing can fall between the two.
                    const sub = ws.subscribe({ type: 'subscribe_trigger',
                                               trigger: { platform: 'state', entity_id: WATCH } },
                        ev => set_state(ev.event.variables.trigger.to_state));
                    yield sub.ready;
                    for (const s of (yield ws.request({ type: 'get_states' })).result)
                        if (WATCH.includes(s.entity_id)) set_state(s);
                    available.set(true);
                    ready();                    // field.ready() and socket.use() resolve now
                }
            },
            on_close: () => available.set(false),  // reconnects by itself
        });
        bar.on_cleanup(() => { ws = null; });  // the socket closes with the feed's owner
    });

    const states = socket.state({});           // entity id -> { state, name, attributes }
    const set_state = s => states.update(all => ({ ...all, [s.entity_id]:
        { state: s.state, name: s.attributes.friendly_name, attributes: s.attributes } }));

    return {
        states,
        // One shared signal per entity, made on first request and dropped when unread.
        entity: family(id => states.map(all => all[id] ?? null)),
        lights: states.map(all => Object.entries(all)
            .filter(([id]) => id.startsWith('light.'))
            .map(([id, e]) => ({ id, name: e.name, on: e.state === 'on' }))),
        *toggle(id) {                           // callers get a Promise: await ha.toggle(id)
            yield socket.use();                 // opens the socket if nothing reads it
            return ws.request({ type: 'call_service', domain: id.split('.')[0],
                                service: 'toggle', target: { entity_id: id } });
        },
    };
});
```

The same service written directly against libsoup in GJS, under the first stack, is in
[`spikes/gjs/ha-js/`](https://github.com/ankurs47/lunebar/tree/a95952e/spikes/gjs/ha-js), removed in #137 (about 200 lines, tested against a mock Home Assistant server: auth,
`subscribe_trigger`, `get_states`, `call_service`, a dropped connection). The host functions and
the JS layer are what keep users from writing it that way.

**Replacing a built-in service.** Built-in widgets take their service as `source`
(`w.battery({ source: myBattery })`); anything with the same signals works. Rust never calls into
a JS-provided service: widgets read it in JS.

**Cost.** JS work is cheap at a bar's rates: in QuickJS-ng a Home Assistant event (parse 1.2 KB,
update a 300-entry map) takes 65 µs, about 0.13% of a core at 20 events a second
(`docs/research/js-engine-benchmarks.md`). The thing to avoid is per-message work
that grows with state, so the rule for push services is to **filter at the source**: subscribe to
the entities, topics or events the service shows, never the whole stream.

**Sources are code; reductions may be declarative.** A whole source as a spec Rust runs on its own
(a URL, `jq` to pick fields) is rejected: it's less flexible than code, QuickJS-ng is fast enough
for small payloads, and protocols like Home Assistant's need imperative code anyway. Large payloads
are different: a 4.8 MB JSON response took 25 ms of main thread to `JSON.parse` in GJS, and
QuickJS-ng parses several times slower (more than a frame either way),
and JS usually shows a few fields of it. So I/O calls take an optional `pick`, a jq program run on
the thread pool that reduces the result before it reaches JS, inside an otherwise ordinary JS
source ([api.md](api.md#reducing-large-results), #117).
