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
- **State is fields; actions are methods.** Setters are writable fields, not `set_x()` methods. A writable signal is marked `WRITABLE` and has `set`, `update` and `toggle` (`State`, `WritableView`); `is_writable()` checks the mark, so a read-only `Field` or a custom feed's state never passes.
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
- **Small records** (`can`) are frozen objects replaced whole. A record read a field at a time
  (`system.memory`, `system.swap`) is a **live record**: one object, no `id`, each field a signal
  of its own, so `svc.system.memory.percent` needs no `fields()` and a change to `used` doesn't
  wake readers of `total`.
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
- **Always on:** the compositor, the tray host (its `tray` feed, held from the first access),
  `svc.power.stay_awake`, media's `players` feed (held from the first access: the current player
  depends on what started playing since, which only a connection that stays up sees).
- **Holds:** `svc.bluetooth.hold('discovery')`, `svc.brightness.hold('live')`, released with
  their owner. A hold is a feed with no fields, named in the table's `holds`; an unknown intent
  throws.
- **Events** (`svc.<name>.on(event, fn)`) are for what happened without leaving state; the only
  built-in one is media's `seeked`. Handlers count as subscribers. Not built yet: `position`
  covers displays, so `seeked` is only for code that reacts to jumps.
- `available` comes from watching the bus name, outside any feed (except audio: `devices`,
  battery: `battery`, system: `totals` and sensors: `sensors`, which have no bus name, and
  bluetooth: `devices`, which needs an adapter: bluetoothd runs without one).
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
| `system` | `totals` | all but below | `/proc` every `interval` |
| | `details` | `cores`, `cpu_frequency`, `disks` | With totals; cpufreq; disks every 30 s |
| | `processes` | `processes` | A scan of `/proc/<pid>/stat` with totals |
| `sensors` | `sensors` | all | hwmon every `interval` |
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
    system:     { interval: 2 },
    sensors:    { interval: 2, temperature: { chip: 'k10temp', label: 'Tctl' } },
},
```

`linger` applies to any service with feeds. Unknown keys and wrong values fail the config, checked
without making the service. `Services` keeps one `Slot` per built-in service: it holds the options
the config last gave, applies them when the service is made (an unread service is never made for
its options), and on a reload applies them at once, taking each option the config left out back to
its default. A reload that fails any check changes nothing.

## Per service

The fields, items and methods of each service are the docs site's reference:
[docs/services.html](../services.html). What's worth keeping here:

- **Notifications is a JS service** (`js/lunebar/services/notifications/index.js`), not Rust: the freedesktop
  spec covers sending only; count, history and DND are each daemon's own. One adapter per daemon,
  on `bar.dbus` and `bar.follow`, wrapped in `bar.service`: a `daemon` feed (count, DND, abilities;
  the default linger, like any service's) and a `history` feed, so the history runs only while the center reads it.
  What the port showed `bar.service` lacks: `available` is a plain state, so reading only it
  doesn't start a feed (the service sets it false when the feed stops); a feed has no way to
  mirror another signal without an effect that yields before it sets. Method gating (#297) moved
  into `bar.service`; the per-ability check stays here.
- **Lunebar doesn't become a notification daemon:** a bar restarts and reloads far more often than
  a daemon should be down, and popups, timeouts, stacking and replies are a second product. The
  daemon shows popups; Lunebar shows the bell and, where the daemon has none, the center. mako is
  the recommendation (popups, DND and history at the smallest footprint); dunst is a good second;
  swaync is for rich popups and its own panel.
- **`system` is what every Linux machine has:** `/proc` and `statvfs`, never `/sys/class/hwmon`,
  so its fields don't depend on drivers. `procfs` parses `/proc` (it takes older kernels' shorter
  `/proc/stat` lines, and parses fixtures in tests); without swap `swap.percent` is `null`. The
  mount table is parsed here, since `procfs` leaves a space in a path escaped (`\040`); sizes come
  from `rustix`'s statvfs, clocks from cpufreq's sysfs files (no maintained crate). CPU usage is
  the change between two readings, so a start takes a second reading 250 ms after the first, and
  `cpu` keeps its last value until a new one. Disks are the mounts on a `/dev` block device, loop
  devices left out, each device once (btrfs subvolumes share one).
- **`cpu_history` is the service's,** the last 60 readings: a JS `bar.history` would start empty
  in each dropdown built on open, and drops a reading equal to the last (#341). It keeps only
  readings the service takes anyway, never polling for itself, and is cleared when reading
  starts after a stop, so a gap isn't drawn as continuous. `interval` is published, so a graph of
  it names its span. Widgets take a `history` option for another source
  (Prometheus' range API, from config).
- **`processes`** (the busiest by CPU, with their memory share) scans `/proc` only while read:
  about a thousand files a tick, so only an open dropdown asks for it.
- **`sensors` reads hwmon directly,** not lm-sensors: chips found by their `name` file (`hwmonN`
  changes between boots), values from millidegrees, millivolts, milliamps and microwatts. Running
  `sensors -j` would start a process a tick and need a package; linking libsensors would make it
  a hard dependency and need `unsafe`. Lost: `sensors.conf`'s per-board scaling, which matters for
  Super I/O voltages (`nct6775`); chips that label their inputs (`k10temp`, `amdgpu`, `nvme`,
  `asus_ec_sensors`) need none. The reader is ours: a chip or input it can't read is skipped
  alone, never failing the rest. No readings is `available: false`; an unreadable input (ENODATA)
  is left out, and an unset limit (`-273.15`, NVMe's 65535 K, a 0 fan or power limit) is `null`.
  Ids are `<chip>/<input>` (labels repeat across kinds), the chip with `@<device>` when two share
  a name, or `@hwmonN` without a device. ARM boards' CPU is hwmon's `cpu_thermal`. GPU load, VRAM
  and clocks aren't hwmon's: `svc.gpu` (#342).
- **The CPU temperature** is `services.sensors.temperature` if set, else the first of
  `k10temp`/`Tctl`, `zenpower`/`Tdie`, `coretemp`/`Package id 0`, `cpu_thermal`, `acpitz`.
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
  carries it). `f.event` is not built yet. While `available` is false the service's methods throw
  `<name>: unavailable` (an `async` one rejects; a plain function returning a Promise can't be told
  apart, so it throws); the wrapper only checks, so a method still runs and logs under its caller. `lunebar msg services` lists them after
  the built-ins: the host asks the runtime's `custom_services` command for each feed's state.
- **The last error is listed:** an error logged under a custom service's name is kept (its first
  line, with `file:line`) and shown as `last_error` in `lunebar msg services`, so a feed that
  failed isn't only a line in the log. Errors are filed under the service because `call` reports
  inside the owner it ran the callback for.
- **Options are a signal:** `setup` runs before the config's `services.<name>` is known, so it
  gets them as `options`, `{}` until the config loads, read by a feed when it starts.
- **Filter at the source:** subscribe to what the service shows, never the whole stream.
- **Sources are code;** only reductions are declarative (`pick`). A whole source as a spec Rust
  runs was rejected.
- Rust never calls into a JS service; widgets read it in JS.
