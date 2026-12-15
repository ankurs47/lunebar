# Services

The data and actions behind the standard widgets. Built-in services are Rust, pushing plain values
through the bridge; config code sees them as `svc.<name>`, each field a signal
([../api.html](../api.html#services)).

## Decisions

- **Built-in services are Rust:** some sources aren't reachable from JS (libpulse, Wayland
  protocols), the field table is a typed contract, services outlive reloads, and parsing stays off
  the interpreter. JS can replace any of them (`source` option).
- **Work follows demand**: a feed runs while any of its fields is read, lingers 10 s, then
  stops. Only intents (Bluetooth discovery, fast DDC/CI) are held explicitly.
- **State is fields; actions are methods.** Setters are writable fields, not `set_x()` methods.
- **Data, not presentation:** no icons from thresholds, colors or formatted strings.
- **Missing is `available: false`** with neutral values, never an error per update.
- D-Bus proxies never auto-start a daemon and time out after 5 s. GeoClue is the one exception
: a system service made to be started on demand, which exits when unused.

## Conventions

- Names are `snake_case`; booleans are adjectives (`muted`, not `is_muted`); collections plural.
- **Writes** go to the daemon; the field changes when it confirms. Writes coalesce (one in flight,
  newest waiting, equal values dropped). A set to the field's current value is ignored in JS unless
  a write is outstanding, so a picker or switch needs no check of its own. A failed write is
  logged.
- **Pending until the first snapshot:** every field is
  [pending](../api.html#pending) until the service first publishes, after which a field never returns
  to it (stopped keeps the last values).
- **Method names say what they act on** where a verb is ambiguous (`connect_device()`).
- **Units:** levels 0–100, durations in seconds, times Unix seconds, sizes bytes, rates bytes/s,
  temperatures °C.
- **Doesn't apply, or unknown to the daemon:** `null`, never `NaN`, `0` or `-1`
  (`battery.percent` without a battery, `strength` on a wired link, `time_to_empty` while
  charging).
- **Lists of live items** with a stable unique `id`; an item's changes notify on its own fields.
  Each service documents its order.
- **Small records** (`memory`, `can`) are frozen objects replaced whole.
- **Current item** properties (`sink`, `player`, `focused_window`) plus scalar shortcuts
  (`svc.audio.volume`).
- Items tied to a monitor carry `output` (connector name).
- Icon names the source supplies pass through as `icon` or `app_id`.

## Methods

| Kind | Mark | Returns | On failure |
| --- | --- | --- | --- |
| Writable field | **w** | At once | Logged; the field stays |
| Command confirmed by a field change | **s** | At once | Logged |
| Operation whose outcome matters | **a** | Promise | Rejects `"<service>: <action>: <reason>"`; `AbortError` when its owner goes |

An async call holds its feed while it runs. A method whose capability is missing throws naming it.

## Lifecycle

- **Feeds.** Every field belongs to one feed. A feed runs while any of its fields has a subscriber;
  the service connects while any feed runs. One service object per process, made on first access;
  an unread service never touches D-Bus or the disk.
- **Subscribers are computations**, counted by the JS wrapper per feed. A widget subscribes while
  built, not while visible: `visible: false` and `collapse` keep subscriptions; `w.show`, a closed
  dropdown and an unplugged output drop them. The wrapper asks the host to start a feed in a
  microtask after the read, never during it: a service may publish as it starts (backlights are
  read then), and a reader can't take that write.
- **Linger** 10 s by default (`services: { network: { linger: 30 } }`; `0` stops at once). A
  runtime shut down on reload releases its feeds, which linger, so the next one doesn't reconnect.
- **Stopped is not empty:** last values stay until a fresh snapshot replaces them.
- **Touches:** `.peek()`, a `.get()` outside a computation, a write or a method runs the feed for
  the linger period (at least 5 s); writes and methods on a stopped service wait for the
  connection (5 s).
- **Always on:** the compositor, the tray host (from first access), `svc.power.stay_awake`, media's
  `players` feed (held from the first access: the current player depends on what started playing
  since, which only a connection that stays up sees).
- **Holds:** `svc.bluetooth.hold('discovery')`, `svc.brightness.hold('live')`, released with
  their owner. A hold is a feed with no fields, named in the table's `holds`; an unknown intent
  throws.
- **Events** (`svc.<name>.on(event, fn)`) are for what happened without leaving state; the only
  built-in one is media's `seeked`. Handlers count as subscribers. Not built yet: `position`
  covers displays, so `seeked` is only for code that reacts to jumps.
- `available` comes from watching the bus name, outside any feed (except audio: `devices`, and
  battery: `battery`).
- `lunebar msg services [--verbose]` shows feeds, subscribers and holds.

| Service | Feed | Fields | Work while running |
| --- | --- | --- | --- |
| `audio` | `devices` | all but streams | libpulse, subscribed to sinks, sources, server |
| | `streams` | `streams`, `recordings` | Sink inputs and source outputs |
| `network` | `state` | all but below | NetworkManager signals |
| | `networks` | `networks` | Wi-Fi scan every 10 s |
| | `rates` | `rx_rate`, `tx_rate` | Interface counters each second |
| `bluetooth` | `devices` | all | BlueZ object manager |
| `battery` | `battery` | all | UPower proxies |
| `power` | `power` | `profile`, `profiles`, `degraded`, `can` | power-profiles-daemon; logind `Can*` |
| `media` | `players` (held for good) | `available`, `players`, `player` | MPRIS names and properties |
| | `position` | `position` | The backend reads it on start, `Seeked` and status, track or rate changes; the service counts on from it, ticking on each whole second of the track while playing |
| `system` | `totals` | `cpu`, `memory`, `swap`, `load`, `temperature`, `uptime` | `/proc` every `interval` |
| | `details` | `cores`, `sensors`, `fans`, `disks` | With totals; disks every 30 s |
| `brightness` | `levels` | all | Backlight sysfs each second; DDC/CI every 30 s |
| | `live` (a hold) | none | DDC/CI every 2 s |
| `location` | `location` | all | A GeoClue client; `/etc/localtime` watched |
| `tray`, `compositor` | always on | all | SNI host; compositor IPC or protocols |

## Missing services

While unavailable: lists empty, strings, numbers and objects `null`, booleans `false`;
methods throw `"<service>: unavailable"`. Availability is live (bus name owner, udev). A missing
optional source leaves only its fields neutral (no power-profiles-daemon: `profile` is `null`,
logind actions still work). `bar.caps` is different: fixed at startup, about the compositor.

## Options

```js
services: {
    audio:      { max_volume: 150 },          // default 100
    media:      { ignore: [/^playerctld/] },   // planned: `playerctld` is always skipped for now
    brightness: { ddc: true, min: 1 },
    system:     { interval: 2, temperature: { chip: 'k10temp', label: 'Tctl' } },
},
```

`linger` applies to any service with feeds. Unknown keys fail the config.

## Per service

The fields, items and methods of each service are the docs site's reference:
[docs/services.html](../services.html). What's worth keeping here:

- **Notifications is a JS service** (`js/lunebar/notifications.js`), not Rust: the freedesktop
  spec covers sending only; count, history and DND are each daemon's own. One adapter per daemon,
  on `bar.dbus` and `bar.follow`; it moves onto `bar.service` once custom services land.
- **Lunebar doesn't become a notification daemon:** a bar restarts and reloads far more often than
  a daemon should be down, and popups, timeouts, stacking and replies are a second product. The
  daemon shows popups; Lunebar shows the bell and, where the daemon has none, the center. mako is
  the recommendation (popups, DND and history at the smallest footprint); dunst is a good second;
  swaync is for rich popups and its own panel.
- **Location's fallback is the system time zone** (GeoClue may be off or refused): the zone's
  principal city from tzdata's `zone1970.tab`. No third-party IP lookup: it sends the IP elsewhere,
  is wrong behind a VPN, and GeoClue already uses the IP as its last resort. On Hyprland, Niri and
  Sway there is no GeoClue agent to ask the user, so allowing Lunebar needs
  `/etc/geoclue/conf.d/90-lunebar.conf` (packaging will ship it).

## Custom services

`bar.service(name, setup)` follows the same lifecycle as built-ins. The shape is on the
site ([docs/api.html](../api.html#services)); the decisions:

- **`setup` runs at the call,** not on first access: it only declares, and an error in it
  surfaces at the line that made the service. Its code logs under the service's name (the owner
  carries it). `f.event` and `available` gating methods are not built yet. `lunebar msg services` lists them after
  the built-ins: the host asks the runtime's `custom_services` command for each feed's state.
- **Filter at the source:** subscribe to what the service shows, never the whole stream.
- **Sources are code;** only reductions are declarative (`pick`). A whole source as a spec Rust
  runs was rejected.
- Rust never calls into a JS service; widgets read it in JS.
