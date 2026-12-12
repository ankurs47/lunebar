# Services

The data and actions behind the standard widgets. Built-in services are Rust, pushing plain values
through the bridge; config code sees them as `svc.<name>`, each field a signal
([api.md](api.md#services-in-js)).

## Decisions

- **Built-in services are Rust:** some sources aren't reachable from JS (libpulse, Wayland
  protocols), the field table is a typed contract, services outlive reloads, and parsing stays off
  the interpreter. JS can replace any of them (`source` option).
- **Work follows demand** (#102): a feed runs while any of its fields is read, lingers 10 s, then
  stops. Only intents (Bluetooth discovery, fast DDC/CI) are held explicitly.
- **State is fields; actions are methods.** Setters are writable fields, not `set_x()` methods.
- **Data, not presentation:** no icons from thresholds, colours or formatted strings.
- **Missing is `available: false`** with neutral values, never an error per update.
- D-Bus proxies never auto-start a daemon and time out after 5 s. GeoClue is the one exception
  (#234): a system service made to be started on demand, which exits when unused.

## Conventions

- Names are `snake_case`; booleans are adjectives (`muted`, not `is_muted`); collections plural.
- **Writes** go to the daemon; the field changes when it confirms. Writes coalesce (one in flight,
  newest waiting, equal values dropped). A set to the field's current value is ignored in JS unless
  a write is outstanding, so a picker or switch needs no check of its own. A failed write is
  logged.
- **Pending until the first snapshot:** every field is
  [pending](api.md#pending) until the service first publishes, after which a field never returns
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
  `players` feed.
- **Holds:** `svc.bluetooth.hold('discovery')`, `svc.brightness.hold('live')`, released with
  their owner. A hold is a feed with no fields, named in the table's `holds`; an unknown intent
  throws.
- **Events** (`svc.<name>.on(event, fn)`) are for what happened without leaving state; the only
  built-in one is media's `seeked`. Handlers count as subscribers.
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
| `media` | `players` (always on) | players and fields | MPRIS names and properties |
| | `position` | `position` | Each second while playing, plus `Seeked` |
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
    media:      { ignore: [/^playerctld/] },
    brightness: { ddc: true, min: 1 },
    system:     { interval: 2, temperature: { chip: 'k10temp', label: 'Tctl' } },
},
```

`linger` applies to any service with feeds. Unknown keys fail the config.

## Per service

### `svc.audio` (libpulse, #39)

Serves pipewire-pulse and PulseAudio. A lost server empties lists, sets `available` false and
retries every 2 s.

| Field | Type | Notes |
| --- | --- | --- |
| `available` | boolean | The server answers |
| `sink`, `source` | device or null | Default if listed, else first |
| `volume`, `muted` | number, boolean | **w**; default sink |
| `mic_volume`, `mic_muted` | number, boolean | **w**; default source |
| `sinks`, `sources` | devices | By name; monitors and unplugged ports left out |
| `streams`, `recordings` | streams | Apps playing; apps recording (monitor recordings left out) |
| `max_volume` | number | From options; writes clamp to it |

Device: `id`, `name`, `short_name`, `icon`, `form_factor` (`device.form_factor`: `headphone`,
`headset`, `speaker`, `tv`, ...; or `null`), `volume` (**w**, loudest channel; writes keep
balance), `muted` (**w**), `default`, `ports` (`{ id, name, available, kind }`, `kind` the port
type in snake_case, `headphones`, `speaker`, `hdmi`, ..., or `null`; libpulse ≥ 14), `port`
(**w**). Methods: `make_default()` **s**.
Stream: `id`, `app`, `app_id`, `title`, `volume` (**w**), `muted` (**w**), `device`. Methods:
`move_to(device_id)` **s**.

### `svc.network` (NetworkManager, #41)

| Field | Type | Notes |
| --- | --- | --- |
| `state` | string | `connected`, `connecting`, `disconnected`, `asleep` |
| `connectivity` | string | `full`, `limited`, `portal`, `none`, `unknown` |
| `primary` | link or null | Carries the default route |
| `links` | links | Active connections, VPNs included; primary first |
| `has_wifi`, `wifi_enabled` | boolean | `wifi_enabled` **w** |
| `networks` | networks | One per SSID; active first, then by strength |
| `connections` | profiles | Saved profiles |
| `rx_rate`, `tx_rate` | number | Primary link, bytes/s |

Link: `id`, `kind` (`wifi`, `ethernet`, `vpn`, `other`), `name`, `device`, `strength`,
`addresses`, `gateway`, `dns`, `hw_address`; `deactivate()` **a**.
Network: `id`/`ssid`, `strength`, `security` (`open`, `wep`, `wpa2`, `wpa3`, `enterprise`), `band`,
`active`, `known`; `join({ password })` **a** (60 s; WEP and enterprise reject "needs the
connection editor"; the password goes over D-Bus only); `forget()` **a** (deletes every saved
profile for the SSID, which takes down an active one; rejects "not saved"; NetworkManager may ask
polkit for a system profile).
Profile: `id` (UUID), `name`, `kind`, `active`; `activate()`, `deactivate()` **a**.
`svc.network.scan()` **a** (15 s at most).

### `svc.bluetooth` (BlueZ, #42)

Fields: `available`, `powered` (**w**), `discovering` (true while held), `devices` (connected,
then paired, then by name; unnamed left out).
Device: `id` (address), `name`, `icon`, `paired`, `trusted` (**w**), `connected`, `busy`,
`battery`. Methods **a**: `connect_device()`, `disconnect_device()`, `pair()` (no PIN until #70),
`forget()`.

### `svc.battery` (UPower, #40)

Fields: `available` (a present laptop battery), `percent`, `state` (`charging`, `discharging`,
`full`, `not_charging`, `empty`, `unknown`), `on_battery`, `time_to_empty`, `time_to_full`, `rate`
(W), `devices` (every battery but AC, laptop first; listed even without a laptop battery).
Battery: `id`, `name`, `kind` (`battery`, `mouse`, `keyboard`, `headset`, ...), `percent`,
`state`, `icon`. UPower's 0 for unknown time or rate becomes `null`. No methods.

### `svc.power` (logind, power-profiles-daemon, idle inhibit)

Fields: `available` (logind), `profile` (**w**; `power-saver`, `balanced`, `performance`, or
`null`), `profiles`, `degraded` (reason or `null`), `can` (`{ suspend, hibernate, reboot,
power_off }`, from logind's `Can*` when the feed starts; `challenge` counts as allowed),
`stay_awake` (**w**, outside any feed: a 1×1 click-through overlay surface of Lunebar's own holding
an idle inhibitor while `true`, so it works whatever covers the bars; needs `bar.caps.stay_awake`;
held across reloads until written `false`).
Methods **a**: `lock()` (logind's `Session.Lock` on the caller's session, which the session's
locker answers), `suspend()`, `hibernate()`, `reboot()`, `power_off()` (the manager's, with
interactive authorization). Logout is `svc.compositor.quit()`.

### `svc.media` (MPRIS, #43)

Fields: `available` (always, with a session bus), `players` (stopped players with no track and
`ignore`d names left out), `player` (the selected one, else most recently playing, else last),
`position` (seconds).
Player: `id` (bus name), `name`, `app_id`, `status`, `title`, `artist`, `album`, `art_url`,
`length`, `can` (`{ play, pause, next, previous, seek }`), `shuffle` (**w**), `loop` (**w**:
`none`, `track`, `playlist`), `volume` (**w**).
Methods **s**: `svc.media.select(id)`, `play_pause()`, `next()`, `previous()`; on a player also
`play()`, `pause()`, `stop()`, `seek(seconds)`. Event `seeked` → `{ player, position }`.

### `svc.compositor` (backends, R11)

| Field | Notes |
| --- | --- |
| `available` | Always `true` |
| `name` | `hyprland`, `niri`, `sway`, `generic`; for compositor-specific commands only |
| `outputs` | Compositor order |
| `workspaces` | By output, then index; special workspaces left out. `caps.workspaces` |
| `windows` | `caps.windows` |
| `focused_output`, `focused_workspace`, `focused_window` | Item or null |
| `keyboard_layout`, `keyboard_layouts` | `caps.keyboard_layout` |
| `mode` | Sway mode or Hyprland submap; `null` for default. `caps.modes` |
| `overview` | Niri's overview. `caps.overview` |

Output: `id` (connector), `description`, `focused`, `scale`.
Workspace: `id` (string), `index` (1-based on its output), `name`, `output`, `active`, `focused`,
`urgent`.
Window: `id`, `title`, `app_id`, `workspace`, `output`, `focused`, `urgent`, `floating`,
`fullscreen`, `column` (scrolling layouts, else `null`).
Methods **s**: `workspace.focus()`, `focus_workspace(id)`, `window.focus()`, `window.close()`,
`window.move_to(workspace_id)`, `set_keyboard_layout_index(i)`, `next_keyboard_layout()`,
`toggle_overview()`, `power_off_monitors()`, `quit()`, each gated by its capability. No raw
command method: use `bar.exec` or the compositor's socket.

### `svc.system` (`/proc`, `/sys`, #44)

Fields: `cpu`, `cores`, `memory` and `swap` (`{ total, used, available, percent }`), `load`
(1/5/15 min), `temperature` (configured sensor, else CPU package, else `null`), `sensors` (`id`,
`chip`, `label`, `celsius`), `fans` (`id`, `chip`, `label`, `rpm`), `disks` (`id` = mount point,
`total`, `used`, `free`), `uptime`. Read every `interval` (2 s). No methods; GPU and processes later.
Planned: `memory` and `swap` become live items, so `svc.system.memory.percent` is a signal.

### `svc.brightness` (backlight, DDC/CI, #45)

Fields: `available`, `level` (**w**; backlight, else first DDC/CI monitor), `displays` (backlight
first, then monitors by bus). Display: `id` (`backlight:<name>` or `ddc:<bus>`), `name`
(`Built-in display` or the monitor's model), `kind` (`backlight`, `ddc`), `level` (**w**; `null`
until a monitor's first read), `output` (the DRM connector; a backlight whose driver doesn't name
one takes the connected eDP/LVDS/DSI panel).

- **Backlight:** read from `/sys/class/backlight` each second while the feed runs; written
  through logind `Session.SetBrightness`, so no sysfs write access is needed. Polled rather than
  watched: the kernel reports a level change only as a uevent, which needs udev (a C dependency)
  for two small reads a second saves.
- **DDC/CI:** `ddcutil detect --terse` finds the monitors when the feed starts (and again after a
  failed read, which notices one unplugged); `getvcp 10 --brief` reads, `setvcp 10 <n> --noverify`
  writes. Each is an async subprocess with a timeout (5 s; detect 15 s), never a blocking call. A
  read started before a write is dropped, so a slider doesn't jump back. Without ddcutil, no
  monitors are listed. A monitor plugged in later shows on the feed's next start (#45 follow-up).
- `hold('live')` reads monitors every 2 s rather than 30 s; it runs the levels with it. Released
  with its owner, then lingers like any feed.
- Writes coalesce per display (one in flight, the newest waiting) and are clamped to `min`–100.
  Options: `ddc` (default `true`) and `min` (default `1`, so a slider never blanks a panel).

### `svc.location` (GeoClue, the time zone, #234)

Where the machine is, for widgets that depend on it (weather; later sunrise and sunset), following
a laptop as it travels with no config edits.

Fields: `available` (`false`: no source knows), `latitude`, `longitude` (degrees), `accuracy`
(metres; `null` for the time zone), `source` (`'geoclue'`, `'time_zone'`). Pending until the first
answer, so a widget can tell "not yet known" (pending) from "no location" (`available: false`)
and from a coarse one (`source: 'time_zone'`). No methods.

Sources, best first:

1. **GeoClue** (`org.freedesktop.GeoClue2`): the desktop's location service, which finds the
   location from Wi-Fi, GPS or the IP address, and which the user can switch off or limit
   system-wide. Lunebar asks for city-level accuracy as desktop id `lunebar`, with a 1 km
   `DistanceThreshold` so Wi-Fi drift isn't a move (and doesn't refetch a forecast), follows
   `LocationUpdated`, and calls `Stop` when the feed stops. It may be started by D-Bus activation
   (the exception in Decisions).
2. **The system time zone**, when GeoClue is missing, refuses, fails, or gives no fix within
   10 s: the coordinates of the zone's principal city from tzdata's `zone1970.tab` in `$TZDIR`
   (default `/usr/share/zoneinfo`; `Europe/Berlin` gives Berlin), a link (`Asia/Calcutta`) resolved
   through `tzdata.zi`. The zone is `TZ` when set, else the system's (`/etc/localtime`, read with
   the `iana-time-zone` crate). Offline and private; right after a flight once the zone is changed
   by hand or by automatic tools, blind to travel within one zone. `/etc/localtime` is watched
   while the feed runs. A zone without a city (`UTC`) means no location.

A GeoClue fix that comes after the fallback replaces it. No third-party IP lookup: it sends the IP
elsewhere, is wrong behind a VPN, and GeoClue already uses the IP as its last resort.

**Setup without an agent.** On Hyprland, Niri and Sway no GeoClue agent asks the user, so GeoClue
refuses apps its config doesn't allow, and Lunebar uses the time zone. To allow it, as root
(packages ship this file, #146):

```ini
# /etc/geoclue/conf.d/90-lunebar.conf
[lunebar]
allowed=true
system=false
users=
```

Wi-Fi lookups also need GeoClue's location provider: Mozilla's ended in 2024, and current GeoClue
builds default to beaconDB (`[wifi] url=` in `geoclue.conf`). Without one GeoClue falls back to
the IP address, at city accuracy at best.

### `svc.tray` (StatusNotifierItem, #47)

Fields: `available` (registered as host; runs the watcher if none), `items` (registration order;
an app registered twice appears once).
Item: `id`, `sni_id`, `title`, `icon` (theme name or file path), `status` (`active`, `passive`,
`attention`), `tooltip` (plain text), `has_menu`, `menu_only`.
Methods: `activate()` **a** (resolves `false` when the app has no primary action, as
libappindicator's apps haven't: their click means the menu), `secondary_activate()`
**s**, `scroll(dir)` **s**, `menu(parent?)` **a** (plain entries `{ id, label, icon, enabled,
separator, toggle, checked, submenu, children }`), `click_menu(entry_id)` **s**.

- **Starts on first read only:** apps that see a host hide into the tray on close, so nothing
  touches `svc.tray` before `w.tray` does; then it stays for the process.
- **Icons:** theme names, `IconThemePath` lookups, paths, or pixmaps; pixmaps and menu
  `icon-data` are written as PNG files under `$XDG_RUNTIME_DIR/lunebar/tray/<pid>/`.
- **Quirks handled:** registration by name, bare path or both; KDE and freedesktop interfaces;
  per-property reads when `GetAll` fails; any item signal re-reads it (at most every 100 ms); items
  go after 500 ms without an owner or when they stop answering; watcher takeover; Ayatana
  secondary activate; dbusmenu `AboutToShow`, lazy submenus, mnemonics.
- **Not yet:** items registered with an earlier watcher, menus changing while open,
  `ContextMenu`-only items, overlay icons.

### `svc.notifications` (JS, #244)

Fields: `available`, `daemon` (`'swaync'`, `'mako'`, `'dunst'`, or `null`), `count` (every
notification not yet dismissed, as swaync counts: a popup that timed out still counts), `dnd` (**w**), `can` (`{ panel, dnd, history, dismiss, actions }`),
`history`. Methods: `toggle_panel()`, `dismiss(id)`, `clear()`, `invoke(id, key)`, all **s**, each
throwing without its ability (`clear` needs `dismiss`). Used by the bell, its centre and the
quick-settings DND tile (#49).

- **`history`:** `{ id, app, app_icon, summary, body, time, urgency, actions, live }`, newest
  first; `urgency` is `low`, `normal` or `critical`, `actions` `[{ key, label }]`, `live` true
  while the daemon shows it. Read only while something reads it (the centre, while open; mako's
  count, which is its length). Empty without `can.history`.
- **`can.panel`** is true for every supported daemon: swaync's `toggle_panel()` opens swaync's
  panel; for mako and dunst it toggles Lunebar's centre (`bar.dropdown.toggle('notifications')`).
- **Actions** run on live notifications only: a daemon invokes only what it shows, and the
  sending app has usually stopped listening once its notification closed. After `invoke`, the
  history is read again, since mako answers success for a missing id or key.

**Which daemon.** Lunebar doesn't become one: a bar restarts and reloads far more often than a
daemon should be down, and popups, timeouts, stacking and replies are a second product. The
daemon shows popups; Lunebar shows the bell and, where the daemon has none, the centre.
**mako is the recommendation:** once Lunebar owns the bell and centre, the daemon needs only
popups, DND and history, which mako does, at the smallest footprint, over a clean D-Bus
interface, with no second centre. dunst is a good second (X11, or its rules and pause levels).
swaync is for rich popups (inline replies, images) and its own GTK panel over a bar-themed one.

- **Not Rust:** the freedesktop notification spec covers sending only; count, history and DND are
  each daemon's own. So one service in JS (`js/lunebar/notifications.js`) with an adapter per
  daemon, on `bar.dbus` and `bar.follow`. It moves onto `bar.service` with #205.
- **Detection:** a watch on `org.freedesktop.Notifications`; each new owner's
  `GetServerInformation()` names the daemon and picks the adapter. A daemon without one leaves
  `available` false and is logged once at `info`. Switches are live.
- **swaync** (`swaync.js`): `swaync-client --subscribe-waybar` through `bar.follow` for `count`
  (`text`) and `dnd` (`alt` starting `dnd-`); `-dn`/`-df` set DND, `-t -sw` toggles the panel.
  `can` is `panel` and `dnd`; no history (swaync's isn't listable from outside).
- **mako** (`mako.js`): `fr.emersion.Mako` at `/fr/emersion/Mako` on mako's connection. The
  `Notifications` property (invalidated on every add and close; the proxy fetches it) is the shown
  list; `dnd` is the mode `'do-not-disturb'` (mako's docs' name; an option
  comes with #205) in `Modes`, set with `SetModes` keeping the other modes. `history` is the shown
  list plus `ListHistory`, read again on each change, less what Lunebar hides, and `count` is its
  length. mako gives no time, so `time` is when Lunebar first saw it shown, and `null` (the
  centre shows none) for what was there before Lunebar started. `invoke` is `InvokeAction(id, key)`. `dismiss` of a shown one runs `makoctl
  dismiss -n <id> --no-history` (`DismissNotifications` takes the id as a `u` in an `a{sv}`, which
  `bar.dbus` can't type); mako can't drop a past one, so Lunebar hides it, keyed by id and content
  (ids restart with mako), for the runtime. `clear` hides the history and dismisses all shown
  outside it (`DismissNotifications({ all, history: false })`).
- **dunst** (`dunst.js`): `org.dunstproject.cmd0` at `/org/freedesktop/Notifications`. Its
  properties announce changes: `count` is `displayedLength` + `waitingLength` + `historyLength`
  (shown, held back while paused, and past), `dnd` the `paused` property (written to set it; pause levels aren't mapped).
  `history` is `NotificationListHistory`, read again as `historyLength` changes; dunst can't list
  what it shows, so the centre has only its history. `time` comes from dunst's boot-clock
  timestamp and `/proc/uptime`. `dismiss` is `NotificationRemoveFromHistory`, `clear`
  `NotificationClearHistory`. No `actions`: dunst invokes only by position or through its menu.
- Runs only while read: the name watch, the server query, the stream or proxy all stop with the
  last reader.
- **Tests:** each adapter against its daemon's interface scripted on a private bus
  (`host::fake_object`: the XML, replies and properties as GVariant text, calls recorded).

## Custom services

Rust host functions do the plumbing (HTTP, WebSocket, D-Bus, processes, files, secrets); the JS
layer is what users write against ([api.md](api.md#services-in-js)). A Home Assistant service over
its WebSocket API:

```js
const WATCH = ['light.desk', 'sensor.washer_time_remaining'];

export default bar.service('home_assistant', ({ available, feed, family }) => {
    let ws = null;
    const socket = feed('socket', ({ ready }) => {
        available.set(false);
        ws = bar.ws('ws://homeassistant.local:8123/api/websocket', {
            request_id: 'id',
            *on_message(msg, ws) {
                if (msg.type === 'auth_required')
                    ws.send({ type: 'auth', access_token: yield bar.secret('ha_token') });
                else if (msg.type === 'auth_ok') {
                    yield ws.subscribe({ type: 'subscribe_trigger',
                        trigger: { platform: 'state', entity_id: WATCH } },
                        ev => set_state(ev.event.variables.trigger.to_state)).ready;
                    for (const s of (yield ws.request({ type: 'get_states' })).result)
                        if (WATCH.includes(s.entity_id)) set_state(s);
                    available.set(true);
                    ready();
                }
            },
            on_close: () => available.set(false),
        });
        bar.on_cleanup(() => { ws = null; });
    });
    const states = socket.state({});
    const set_state = s => states.update(all => ({ ...all, [s.entity_id]: s }));
    return {
        states,
        entity: family(id => states.map(all => all[id] ?? null)),
        *toggle(id) {
            yield socket.use();
            return ws.request({ type: 'call_service', domain: id.split('.')[0],
                                service: 'toggle', target: { entity_id: id } });
        },
    };
});
```

- **Filter at the source:** subscribe to what the service shows, never the whole stream. A Home
  Assistant event costs about 65 µs in QuickJS-ng.
- **Sources are code;** only reductions are declarative (`pick`). A whole source as a spec Rust
  runs was rejected.
- Rust never calls into a JS service; widgets read it in JS.
