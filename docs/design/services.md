# Services

Services are the Rust side of the standard widgets: audio, network, Bluetooth, battery, power,
media, compositor, system stats, brightness and tray. Lua sees them as `bar.services` (usually
bound to `svc`), and built-in widgets read the same objects. How their values reach Lua (one signal
per property, converted on first read and cached per version) is in [lua-api.md](lua-api.md),
"Rust services". This file is the object model: conventions, lifecycle, missing services, and what
each service exposes (#12).

## Conventions

- **Properties are fields, actions are methods.** `svc.audio.volume` is a read-only signal;
  `svc.audio:set_volume(50)` is a method. Names are `snake_case`. Booleans are plain adjectives
  (`muted`, `connected`, `focused`), not `is_muted`. Collections are plural nouns.
- **Units.** Levels are percentages from 0 to 100 (numbers, possibly fractional): volume,
  brightness, battery, signal strength, CPU. Durations are seconds, times are Unix seconds, sizes are
  bytes, rates are bytes per second, temperatures are °C. A value that isn't known is `nil`, never
  `0` or `-1`.
- **Data, not presentation.** Services don't pick icons from thresholds, colours or formatted
  strings: that's the widget's job, in Lua and CSS. The exception is an icon name the source itself
  supplies (BlueZ `Icon`, UPower `icon-name`, an MPRIS or stream's desktop entry), passed through as
  `icon` or `app_id`.
- **Collections** (sinks, devices, players, workspaces) are signals of arrays of item tables. Every
  item has an `id` that is stable for as long as the thing exists and unique in its list (a Pulse
  sink name, a Bluetooth address, a D-Bus path, a compositor's workspace id), so `w.each` uses
  `key = "id"`. Each service documents its order.
- **Items are snapshots.** An item is a read-only table; when the device changes, the list carries a
  new table under the same `id`. Items have methods through a shared metatable
  (`sink:set_volume(30)`, `device:connect()`). Methods act by `id`, so an older snapshot still acts
  on the current device, and they raise an error if the device has gone.
- **Current and default.** Where one item matters most there is a signal for it (`svc.audio.sink`,
  `svc.media.player`, `svc.compositor.focused_window`, `nil` when there is none), plus scalar
  shortcuts for its busiest fields (`svc.audio.volume`, `svc.audio.muted`). A bar widget that shows
  only the volume subscribes to `volume` and isn't woken when the sink's port list changes.
- **Per output.** Items tied to a monitor carry `output` (its connector name, e.g. `DP-1`), so a
  widget filters with `:map`: `svc.compositor.workspaces:map(function(l) ... end)`. Each bar knows its
  own output (#21).

## Methods: sync or async

Methods can be called from any callback (they all run as coroutines). Two kinds:

| Kind | Examples | Returns | On failure |
| --- | --- | --- | --- |
| Setters confirmed by a property change | `set_volume`, `set_muted`, `set_level`, `set_profile`, `focus_workspace`, `play_pause` | At once | Logged; the property simply doesn't change |
| Operations whose outcome matters | `connect`, `pair`, `forget`, `scan`, `suspend` | When the operation finishes (async) | Raises an error, `"<service>: <action>: <reason>"`, catchable with `pcall` |

Setters follow the controlled-input rule in [widgets.md](widgets.md): the slider shows the signal,
and the signal moves when the service confirms. Setters coalesce: while a write is in flight only
the newest value waits, so dragging a slider over a DDC/CI monitor (about 0.3 s a write) never builds
a queue, and a value equal to the current or pending one is not sent.

Actions that start something ongoing (Bluetooth discovery) belong to the owner of the code that
called them and stop when it's disposed, so closing the dropdown that started discovery stops it.
Calling a method whose compositor capability is missing raises an error naming the capability
(`compositor: toggle_overview needs caps.overview`); widgets check `bar.caps` first.

## Lifecycle

- **Lazy start.** A service starts when any of its signals is first read (including `available`),
  so an unused service never touches D-Bus or the disk. Calling a method also starts it.
- **Once started it keeps running**, across reloads, until the bar exits. Running services cost
  only their D-Bus subscriptions or event sources; nothing polls without a reader.
- **On-demand signals.** Data that costs something to keep fresh (a radio scan, a poll, a slow
  DDC/CI read) is fetched only while at least one computation subscribes to it, and stops when the
  last subscriber is disposed, usually when a dropdown closes. `:peek()` returns the last value
  without starting the fetch. The on-demand signals:

| Signal | While subscribed |
| --- | --- |
| `svc.network.networks` | Wi-Fi scan about every 10 s |
| `svc.network.rx_rate`, `tx_rate` | Interface counters read each second |
| `svc.media.position` | Position read each second while playing (MPRIS doesn't announce it), plus on `Sought` |
| `svc.brightness.displays` | DDC/CI read every 2 s instead of every 30 s |
| `svc.system.cores`, `sensors`, `fans`, `disks` | Read with the totals each interval (disks every 30 s) |

## Missing services and errors

Every service has an `available` signal: `false` when what it needs isn't there (no BlueZ daemon or
adapter, no laptop battery, no NetworkManager, no backlight or DDC/CI monitor). While unavailable,
the other properties hold neutral values: lists are empty, scalars `nil`, booleans `false`. Methods
raise `"bluetooth: unavailable"`. Availability is live: services watch the D-Bus name owner (and udev
for devices), so starting `bluetoothd` later flips `available` to `true` without a reload. Built-in
widgets hide while their service is unavailable (`visible = svc.battery.available`).

Where a service combines sources, a missing optional source leaves just its properties neutral:
without power-profiles-daemon, `svc.power.profiles` is empty and `profile` is `nil`, while the
logind actions still work.

`available` differs from `bar.caps`: capabilities describe the compositor backend and are fixed at
startup; availability describes system daemons and devices and can change at any time.
`svc.compositor` is always available (the generic backend is the fallback) and uses `bar.caps` for
its features; a field the backend can't fill is `nil`.

A service that loses its daemon mid-session (NetworkManager restarted) goes unavailable and
reconnects when the name reappears; the error is logged once, not per update.

## Options

Service options sit in the config's return table under `services`. They are applied when the
service starts and again on each reload, without restarting it:

```lua
return {
  bars = { ... },
  services = {
    audio      = { max_volume = 150 },              -- default 100
    media      = { ignore = { "playerctld" } },      -- bus names, Lua patterns
    brightness = { ddc = true, min = 1 },            -- min keeps the panel from going black
    system     = { interval = "2s", temperature = { chip = "k10temp", label = "Tctl" } },
  },
}
```

## Per service

Methods are listed with their kind: **s** for setters (return at once), **a** for async.

### `svc.audio`: libpulse over pipewire-pulse (#39)

| Property | Type | Notes |
| --- | --- | --- |
| `available` | boolean | A Pulse server (pipewire-pulse) answers |
| `sink`, `source` | device or nil | Default output and input |
| `volume`, `muted` | number, boolean | Shortcuts for the default sink |
| `mic_volume`, `mic_muted` | number, boolean | Shortcuts for the default source |
| `sinks`, `sources` | list of devices | Monitor sources left out; ordered by name |
| `streams` | list of streams | Apps playing, for a mixer |
| `recordings` | list of streams | Apps recording, for a microphone-in-use indicator |

Device: `id` (Pulse name), `name` (description), `icon`, `volume`, `muted`, `default`, `ports`
(`{ id, name, available }`), `port` (active port id).
Stream: `id`, `app` (application name), `app_id` (for `w.icon`), `title` (media name), `volume`,
`muted`, `device` (sink or source id).

| Method | Kind |
| --- | --- |
| `svc.audio:set_volume(v)`, `set_muted(b)`, `set_mic_volume(v)`, `set_mic_muted(b)` | s |
| `device:set_volume(v)`, `set_muted(b)`, `set_port(id)`, `set_default()` | s |
| `stream:set_volume(v)`, `set_muted(b)`, `move_to(device_id)` | s |

Volume is clamped to `max_volume`.

### `svc.network`: NetworkManager (#41)

| Property | Type | Notes |
| --- | --- | --- |
| `available` | boolean | NetworkManager on the system bus |
| `state` | string | `"connected"`, `"connecting"`, `"disconnected"`, `"asleep"` |
| `connectivity` | string | `"full"`, `"limited"`, `"portal"`, `"none"`, `"unknown"` |
| `primary` | link or nil | The connection carrying the default route |
| `links` | list of links | Active connections, VPNs included; primary first |
| `has_wifi`, `wifi_enabled` | boolean | A Wi-Fi device exists; its radio is on |
| `networks` | list of networks | On demand (scans). Grouped by SSID, hidden SSIDs left out; active first, then by strength |
| `connections` | list of profiles | Saved profiles, for VPN toggles |
| `rx_rate`, `tx_rate` | number | On demand. The primary link's bytes per second |

Link: `id` (active connection path), `kind` (`"wifi"`, `"ethernet"`, `"vpn"`, `"other"`), `name`
(profile name or SSID), `device` (interface), `strength` (Wi-Fi only), `addresses` (list of
CIDR strings).
Network: `id` (SSID), `ssid`, `strength`, `security` (`"open"`, `"wpa2"`, `"wpa3"`, `"enterprise"`),
`band` (`"2.4"`, `"5"`, `"6"`), `active`, `known` (a saved profile exists).
Profile: `id` (UUID), `name`, `kind`, `active`.

| Method | Kind |
| --- | --- |
| `svc.network:set_wifi_enabled(b)` | s |
| `svc.network:scan()` | a, returns when results are in |
| `network:connect(opts)` | a. Known and open networks need no `opts`; otherwise `{ password = ... }` (typed passwords wait for #70, but `bar.secret` works) |
| `link:disconnect()`, `profile:activate()`, `profile:deactivate()` | a |

### `svc.bluetooth`: BlueZ via bluer (#42)

| Property | Type | Notes |
| --- | --- | --- |
| `available` | boolean | bluetoothd running with an adapter (the default one is used) |
| `powered`, `discovering` | boolean | |
| `devices` | list of devices | Known and discovered; connected first, then paired, then by name. Unnamed devices left out |

Device: `id` (address), `name`, `icon` (BlueZ icon name), `paired`, `trusted`, `connected`,
`busy` (a connect, disconnect or pair from the bar is in flight), `battery` (percent or nil).

| Method | Kind |
| --- | --- |
| `svc.bluetooth:set_powered(b)` | s |
| `svc.bluetooth:discover()`, `stop_discovery()` | s. Discovery stops when the calling owner is disposed |
| `device:connect()`, `disconnect()`, `pair()`, `forget()` | a. `pair` works for devices that need no PIN; PIN entry waits for #70 |
| `device:set_trusted(b)` | s |

### `svc.battery`: UPower (#40)

| Property | Type | Notes |
| --- | --- | --- |
| `available` | boolean | UPower's display device is a present laptop battery |
| `percent` | number | |
| `state` | string | `"charging"`, `"discharging"`, `"full"`, `"not_charging"`, `"empty"`, `"unknown"` |
| `on_battery` | boolean | Running on battery (AC unplugged) |
| `time_to_empty`, `time_to_full` | number or nil | Seconds, `nil` when UPower doesn't know |
| `rate` | number or nil | Watts |
| `devices` | list of batteries | Every UPower device with a battery: laptop, mouse, keyboard, headset; ordered by kind |

Battery: `id` (D-Bus path), `name` (model), `kind` (`"battery"`, `"mouse"`, `"keyboard"`,
`"headset"`, `"phone"`, ...), `percent`, `state`, `icon`.

No methods. Warning thresholds are widget options, not service ones.

### `svc.power`: logind, power-profiles-daemon, idle inhibit (#40, #46)

| Property | Type | Notes |
| --- | --- | --- |
| `available` | boolean | logind on the system bus |
| `profile` | string or nil | `"power-saver"`, `"balanced"`, `"performance"`; `nil` without power-profiles-daemon |
| `profiles` | list of strings | Profiles the machine offers; empty without the daemon |
| `degraded` | string or nil | Why performance is degraded (`"lap-detected"`, `"high-operating-temperature"`) |
| `can` | table | `{ suspend, hibernate, reboot, power_off }` booleans from logind's `Can*` |
| `stay_awake` | boolean | The bar is inhibiting idle |

| Method | Kind |
| --- | --- |
| `svc.power:set_profile(name)` | s |
| `svc.power:set_stay_awake(b)` | s. An idle-inhibit surface; hypridle and swayidle honour it |
| `svc.power:lock()` | a. logind `LockSession`; the idle daemon runs the locker |
| `svc.power:suspend()`, `hibernate()`, `reboot()`, `power_off()` | a |

Logging out is compositor-specific: `svc.compositor:quit()`.

### `svc.media`: MPRIS (#43)

| Property | Type | Notes |
| --- | --- | --- |
| `available` | boolean | Always `true` with a session bus; no players means an empty list |
| `players` | list of players | Stopped players with no track and `ignore`d bus names left out; in order of appearance |
| `player` | player or nil | The current one: the player picked with `select` if still there, else the one that most recently started playing, else the last |
| `position` | number or nil | On demand. The current player's position in seconds |

Player: `id` (bus name), `name` (identity), `app_id` (desktop entry), `status` (`"playing"`,
`"paused"`, `"stopped"`), `title`, `artist` (artists joined with ", "), `album`, `art_url`,
`length` (seconds), `can` (`{ play, pause, next, previous, seek }`), `shuffle` and `loop`
(`"none"`, `"track"`, `"playlist"`), both `nil` when the player doesn't support them, `volume`.

| Method | Kind |
| --- | --- |
| `svc.media:select(id)` | s |
| `svc.media:play_pause()`, `next()`, `previous()` | s. On the current player |
| `player:play_pause()`, `play()`, `pause()`, `stop()`, `next()`, `previous()` | s |
| `player:seek(seconds)`, `set_shuffle(b)`, `set_loop(mode)`, `set_volume(v)` | s. `seek` is absolute |

### `svc.compositor`: the compositor backend (R11; #30, #34, #54, #57)

| Property | Type | Notes |
| --- | --- | --- |
| `available` | boolean | Always `true` |
| `name` | string | `"hyprland"`, `"niri"`, `"sway"`, `"generic"`. For running compositor-specific commands (the example screenshot menu); widgets use `bar.caps`, never this |
| `outputs` | list of outputs | In the compositor's order |
| `workspaces` | list of workspaces | By output, then index. Special workspaces (Hyprland scratchpads) left out |
| `windows` | list of windows | Needs `caps.windows`; empty otherwise |
| `focused_output`, `focused_workspace`, `focused_window` | item or nil | |
| `keyboard_layout` | string or nil | Needs `caps.keyboard_layout` |
| `keyboard_layouts` | list of strings | |
| `mode` | string or nil | Sway binding mode or Hyprland submap; `nil` for the default. Needs `caps.modes` |
| `overview` | boolean | Niri's overview is open. Needs `caps.overview` |

Output: `id` (connector name), `description` (make, model, serial), `focused`, `scale`.
Workspace: `id` (the compositor's id, string or integer), `index` (1-based position on its output),
`name` (`nil` when unnamed), `output`, `active` (shown on its output), `focused`, `urgent`.
Window: `id`, `title`, `app_id`, `workspace` (id), `output`, `focused`, `urgent`, `floating`,
`fullscreen`, `column` (position in a scrolling layout: Niri, Hyprland's scrolling layout; `nil`
otherwise).

| Method | Kind |
| --- | --- |
| `workspace:focus()`, `svc.compositor:focus_workspace(id)` | s |
| `window:focus()`, `window:close()`, `window:move_to(workspace_id)` | s. Need `caps.windows` |
| `svc.compositor:set_keyboard_layout(i)`, `next_keyboard_layout()` | s. Need `caps.keyboard_layout` |
| `svc.compositor:toggle_overview()` | s. Needs `caps.overview` |
| `svc.compositor:power_off_monitors()`, `quit()` | s. Need `caps.power_off_monitors`, `caps.quit` |

There is no raw command method: compositor-specific commands go through `bar.process` (`niri msg`,
`hyprctl`) or `bar.socket`.

### `svc.system`: `/proc` and `/sys` (#44)

Totals are read once per `interval` (default 2 s) while anything subscribes, shared by every reader.
History for sparklines comes from `bar.history(signal, n)` ([widgets.md](widgets.md)).

| Property | Type | Notes |
| --- | --- | --- |
| `available` | boolean | Always `true` on Linux |
| `cpu` | number | Total CPU percent since the last read |
| `cores` | list of numbers | On demand. Per-core percent |
| `memory`, `swap` | table | `{ total, used, available, percent }` in bytes |
| `load` | table | `{ 1, 5, 15 }` load averages |
| `temperature` | number or nil | The configured sensor, else the CPU package sensor (`k10temp` Tctl, `coretemp` Package) |
| `sensors` | list | On demand. `{ id = "chip/label", chip, label, celsius }` from hwmon |
| `fans` | list | On demand. `{ id, chip, label, rpm }` |
| `disks` | list | On demand, every 30 s. `{ id = mount point, total, used, free }` for real filesystems |
| `uptime` | number | Seconds |

No methods. GPU stats and process lists are later.

### `svc.brightness`: backlight and DDC/CI (#45)

| Property | Type | Notes |
| --- | --- | --- |
| `available` | boolean | A backlight or a DDC/CI monitor was found |
| `level` | number or nil | The primary display: the backlight if there is one, else the first DDC/CI monitor |
| `displays` | list of displays | On demand (faster DDC/CI polling). Backlight first |

Display: `id` (`"backlight:<name>"` or `"ddc:<bus>"`), `name` (monitor model or backlight name),
`kind` (`"backlight"`, `"ddc"`), `level`, `output` (connector, when it can be matched, so a bar can
show its own monitor's brightness).

| Method | Kind |
| --- | --- |
| `svc.brightness:set_level(v)`, `display:set_level(v)` | s. Coalesced; never below `min` |

Backlight levels are written through logind `SetBrightness` and followed through udev events with a
1–2 s poll as fallback; DDC/CI through ddcutil, read every 30 s or every 2 s while `displays` is
subscribed. Changes made with swayosd's keys show up through these.

### `svc.tray`: StatusNotifierItem (#47)

| Property | Type | Notes |
| --- | --- | --- |
| `available` | boolean | The bar registered as a StatusNotifierHost (it runs the watcher if none exists) |
| `items` | list of items | In order of registration |

Item: `id` (bus name and path), `title`, `icon` (themed name or texture, for `w.icon`/`w.image`),
`status` (`"active"`, `"passive"`, `"attention"`), `tooltip`, `has_menu`.

| Method | Kind |
| --- | --- |
| `item:activate()`, `secondary_activate()`, `scroll(dir)` | s |
| `item:menu()` | a. The dbusmenu as a tree of `{ id, label, icon, enabled, toggle, children }`, for a dropdown |
| `item:click_menu(entry_id)` | s |

## Not services

The clock is a built-in widget on a timer; weather, GitHub and the swaync bell are Lua widgets on `bar.poll`, `bar.http` and `bar.process`, and notifications
belong to swaync. Anything else is a custom service in Lua (below).

## Custom services in Lua

A custom service is a Lua module with the same shape as `svc.*`: signals as fields, methods called
with `:`, an `available` signal when what it needs can be missing, and list items with a stable `id`.
There is no registry and no `bar.service` wrapper. `require` caches the module, and there is one
VM, so every bar and widget that requires it shares one instance. LuaLS reads its types from the
module, which a `svc.register("name", M)` registry would lose. Built-in widgets never use Lua
services, so the shape is a convention for users, not something the bar checks.

```lua
-- services/home_assistant.lua
local bar = require("bar")
local M = {}
local base = "http://homeassistant.local:8123/api"
local auth = { Authorization = "Bearer " .. bar.secret("ha_token") }

-- Polled only while something reads it (a dropdown that's open)
M.lights = bar.source { init = {}, start = function(set)
  local p = bar.poll { every = "10s", init = {}, fn = function()
    local states = bar.json.decode(bar.http.get(base .. "/states", { headers = auth }).body)
    local lights = {}
    for _, s in ipairs(states) do
      if s.entity_id:match("^light%.") then
        lights[#lights + 1] = { id = s.entity_id, name = s.attributes.friendly_name, on = s.state == "on" }
      end
    end
    return lights
  end }
  bar.effect(function() set(p:get()) end)
end }

-- Async and raises on failure, like svc methods
function M:toggle(id)
  bar.http.post(base .. "/services/light/toggle", { headers = auth, json = { entity_id = id } })
end

return M
```

**`bar.source { init, start }`** is the one primitive custom services need: a read-only signal
that does its work only while subscribed, as the built-in on-demand signals do. When the first
computation subscribes, `start(set)` runs under its own owner. Polls, effects, streams and
`bar.on_cleanup` handlers created there belong to that owner, which is disposed when the last
subscriber is. `:peek()` returns the last value without starting it. A later subscriber starts it
again, from the last value. This is Svelte's `readable(init, start)` and Solid's `from`. Signals that
should run for the whole session (a bar label's data) need no `bar.source`: a top-level `bar.poll`
already does that.

**Limits.** A Lua service restarts on every reload: its state and connections start fresh, and
polls re-run at once (`bar.persist` is deferred). Lua runs on the main thread under the instruction
budget, so heavy work (a busy socket, a large parse every second) stays a Rust service's job.
