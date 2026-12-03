# Services

Services are the Rust side of the standard widgets: audio, network, Bluetooth, battery, power,
media, compositor, system stats, brightness and tray. Lua sees them as `bar.services` (usually
bound to `svc`), and built-in widgets read the same objects. How their values reach Lua (one signal
per property, converted on first read and cached per version) is in [lua-api.md](lua-api.md),
"Rust services". This file is the object model: conventions, lifecycle, missing services, and what
each service exposes (#12).

## Why services are Rust

Built-in widgets are Lua, written against the same API as custom ones. The services under them are
Rust, and users can still write their own in Lua ([below](#custom-services-in-lua)). Writing the
built-in services in Lua was considered and rejected:

- **Reloads.** Rust services survive a config reload; Lua state doesn't. Lua services would restart on
  every save: the tray's StatusNotifierWatcher would drop every registered item (some apps never
  register again), a Wi-Fi scan or Bluetooth discovery would stop, an in-flight connect or pair would
  lose its result, and audio, network and compositor state would be re-read from scratch, so widgets
  flicker. Fixing that would need persistent connections across VMs, far harder than `bar.persist`
  for values.
- **Reach.** libpulse is a C API with its own event loop; bluer, udev and the Wayland protocols
  (ext-workspace, foreign-toplevel, idle-inhibit) need Rust bindings. Exposing them to Lua means
  writing the Rust binding anyway, plus a Lua API on top. Only the D-Bus services (UPower,
  power-profiles-daemon, logind, MPRIS, NetworkManager) could be Lua at all.
- **Cost.** Lua runs on the GTK main thread under the instruction budget. Parsing a Hyprland event
  burst, diffing NetworkManager's access points or reading `/proc` would compete with drawing. Rust
  services do that on tokio and compare with `PartialEq`, so unchanged data never wakes Lua or makes
  garbage.
- **Isolation.** A Lua error in a shared service would blank every widget reading it. A Rust service
  fails alone, logs once and reconnects.

What Lua services would have bought comes another way:

- **Keeping the I/O API honest.** One D-Bus service (battery or MPRIS) is ported to Lua as a test
  and CI example, not shipped. If it's awkward to write, `bar.dbus` needs work.
- **Replacing a service.** A Lua module of the same shape does that. Built-in widgets take their
  service as an option (`w.battery { source = require("services.my_battery") }`).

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
module, which a `svc.register("name", M)` registry would lose.

**Plain data only.** The shape is a convention the bar doesn't check, with one rule: a service's
signals carry plain data (strings, numbers, booleans, tables of those), and its methods take and
return plain data. No functions, widgets or userdata cross the service boundary. Configs that
follow it keep working if custom services later move to a VM of their own (below). A module passed
to a built-in widget as `source` must also have the fields that widget reads.

A polled service: GitHub, with both requests in parallel and the data fetched only while shown.

```lua
-- services/github.lua
local bar = require("bar")
local M = {}
local auth = { Authorization = "Bearer " .. bar.secret("gh_token") }
local QUERY = [[ ... ]]  -- review requests, my PRs, assigned issues

local function fetch()
  -- Parallel: the total is the slower request, not the sum. The notifications request is
  -- conditional, so an unchanged poll is an empty 304 that doesn't count against the rate limit.
  local work, notifs = bar.all(
    function() return bar.http.post("https://api.github.com/graphql", { headers = auth, json = { query = QUERY } }) end,
    function() return bar.http.get("https://api.github.com/notifications?per_page=50", { headers = auth }) end)
  return { work = bar.json.decode(work.body).data, notifications = bar.json.decode(notifs.body) }
end

-- Fetched only while something reads it; bar.poll follows GitHub's X-Poll-Interval
M.summary = bar.source { init = nil, start = function(set)
  local p = bar.poll { every = "2m", fn = fetch }
  bar.effect(function() set(p:get()) end)
end }

function M:mark_all_read()  -- async; raises on failure, like svc methods
  bar.http.put("https://api.github.com/notifications", { headers = auth, json = { read = true } })
end

return M
```

A push service: Home Assistant over its WebSocket API. Home Assistant's protocol has a handshake,
numbered requests and per-entity events, which imperative Lua handles more simply than any spec.

```lua
-- services/home_assistant.lua
local bar = require("bar")
local M = {}
local WATCHED = { "light.desk", "light.living_room", "sensor.washer_time_remaining" }

local states = bar.state({})          -- entity_id -> state string
local connected = bar.state(false)
M.available = connected:map(function(c) return c end)  -- read-only view
M.states = states:map(function(s) return s end)

local ws = bar.ws {
  url = "ws://homeassistant.local:8123/api/websocket",
  json = true,          -- frames are encoded and decoded in Rust
  request_id = "id",    -- ws:request numbers messages and matches replies by this field
  on_message = function(ws, msg)
    if msg.type == "auth_required" then        -- sent on every (re)connect
      ws:send { type = "auth", access_token = bar.secret("ha_token") }
    elseif msg.type == "auth_ok" then
      connected:set(true)
      -- Filter at the source: only the watched entities, not every state change in the house
      ws:send { id = 1, type = "subscribe_trigger",
                trigger = { platform = "state", entity_id = WATCHED, to = bar.json.null } }
    elseif msg.type == "event" and msg.id == 1 then
      local t = msg.event.variables.trigger
      states:update(function(old)
        local new = {}
        for k, v in pairs(old) do new[k] = v end
        new[t.entity_id] = t.to_state and t.to_state.state or "unknown"
        return new
      end)
    end
  end,
  on_close = function() connected:set(false) end,
}

function M:toggle(id)  -- async; raises on failure
  local r = ws:request { type = "call_service", domain = id:match("^(%w+)%."), service = "toggle",
                         target = { entity_id = id } }
  if not r.success then error("home_assistant: toggle: " .. r.error.message) end
end

return M
```

The connection is created when the module is first required and lives until the next reload. To
connect only while something reads the service, create it inside a `bar.source` instead. A real
service also fetches a snapshot with `get_states` after subscribing, as the Quickshell one does.

**`bar.source { init, start }`**, used in the GitHub example, is a read-only signal that does its
work only while subscribed, as the built-in on-demand signals do. When the first
computation subscribes, `start(set)` runs under its own owner. Polls, effects, streams and
`bar.on_cleanup` handlers created there belong to that owner, which is disposed when the last
subscriber is. `:peek()` returns the last value without starting it. A later subscriber starts it
again, from the last value. This is Svelte's `readable(init, start)` and Solid's `from`. Signals that
should run for the whole session (a bar label's data) need no `bar.source`: a top-level `bar.poll`
already does that.

**The I/O layer is as capable as the Rust services' own.** The goal is the most flexibility for
custom services, so none should be second-class: `bar.http` with every method, conditional
requests and `X-Poll-Interval`; `bar.ws`; `bar.socket` with messages as well as lines;
`bar.dbus` with method calls, signals, name watching and ObjectManager trees (enough to write an
MPRIS or UPower service); `bar.process`, `bar.watch.file`, timers; and `bar.all`/`bar.race` to run
calls in parallel. Details in [lua-api.md](lua-api.md).

**Replacing and extending built-in services.** Built-in widgets take their service as an option,
`w.battery { source = require("services.my_battery") }`, so a Lua module can stand in for a Rust
service. A module can also wrap a Rust service: return the `svc.*` object's signals with derived
ones added, or methods replaced.

**Cost.** Measured in `docs/research/notes.md`, "Lua costs": a call between Lua and Rust costs tens
of nanoseconds; converting a small JSON message to Lua about 6 µs; the Home Assistant service above
at double the Quickshell config's size (300 entities) about 47 µs per event, 0.09% of a core at 20
events a second. The thing to avoid is per-message work that grows with state (copying a
2,000-entity map costs 205 µs), so the rule for push services is to **filter at the source**:
subscribe to the entities, topics or events the service shows, never the whole stream.

**Declarative sources: considered, not now.** A spec Rust runs on its own (a URL, `jq` to pick
fields, a file and a regex) would keep payloads out of Lua and could survive reloads by matching
specs. It was set aside: it's less flexible than Lua, the measured saving is a quarter of a
millisecond per large poll, and protocols like Home Assistant's need imperative code anyway. Revisit
if reload survival or payload size becomes a real problem.

**Limits.** A Lua service restarts on every reload: its state and connections start fresh, and
polls re-run at once (`bar.persist` is deferred); for Home Assistant that's a reconnect and a
snapshot, about a second. Lua runs on the main thread, so the guards in
[architecture.md](architecture.md), "Keeping the main loop responsive", apply: blocking
standard-library calls are async in callbacks, slow callbacks are logged, a watchdog names stalls.

## Later: a services VM

If custom services stall the UI or reload churn hurts, they move to a second Lua VM on a thread of
its own, running a single-threaded tokio runtime. Not in v1; estimated at 4–6 weeks.

- **Not the shared tokio pool.** A Lua VM runs on one thread at a time, and a slow Lua callback on a
  worker would stall the Rust services sharing it. A thread of its own means a stall there only
  slows Lua services.
- **Bridge.** A signal a service exports appears in the UI VM as a read-only proxy; each change
  crosses as converted data (about 6 µs for a small message). Methods become messages: a call from
  a widget runs as a coroutine in the services VM, and the result or error comes back, so on the UI
  side every service method is async. Item methods are rebuilt on the UI side and map to service
  methods by `id`. This is why services export plain data only.
- **Reloads.** The services VM reloads only when its own files change, so editing widgets or CSS
  keeps connections, polls and their values. This, more than isolation, is the reason to build it.
- **Simpler async there.** On the tokio thread a Lua coroutine is a tokio task, so `bar.http.get`
  awaits directly, with no hop between threads, and Rust service updates arrive without GLib.
- **Cost.** Users must know which VM code runs in, shared helpers load twice, and functions can't be
  passed to a service. A VM adds a few hundred KB plus its heap. One VM per service is possible
  (a fresh VM is about 40 KB of Lua heap) if isolation between services matters.
- **Prepared now** by two v1 rules: the plain-data rule above, and a reactive runtime that doesn't
  depend on GLib ([architecture.md](architecture.md)).
