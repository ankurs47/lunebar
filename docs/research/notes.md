# Research notes

Findings from the research session (2 Dec 2026) that aren't in the design doc. The comparison page
`wayland-bar-comparison.html` holds the rest: per-project profiles, scorecard, protocol matrix, and
which of the Quickshell config's features other bars can replicate.

## Name: Lunebar

*Lune* is French for "moon", a nod to Lua (Portuguese for "moon"). Checked on 2 Dec 2026:

| Check | Result |
|---|---|
| GitHub repos (name, description, README, topics) | 0 |
| GitHub user/org `lunebar` | Free |
| crates.io, PyPI, npm, AUR, Repology, Fedora | Free |
| Web | Only restaurants named "Bar Lune" and an unrelated 2013 Windows app, Lunabar |

Rejected, because existing bars use the name: Moonbar (s0cks/moonbar, a Hyprland bar), Luabar
(bibaboulda/Luabar, a Hyprland topbar tool), Sandbar (kolunmi/sandbar, a River bar). LunarBar is a
macOS menu-bar app with 1.5k stars; the name is similar to ours, but a different spelling and
platform.

## Measured resource use

All runs used a headless Sway session at 2560×1440, with a 15–20 s settle and then 30 s of idle
sampling. Reproduce them with `tools/bench/`.

| Bar | PSS | RSS | Idle CPU |
|---|---|---|---|
| Waybar, default config | 32 MB | 75 MB | 0.40% |
| Quickshell, one-clock bar | 64 MB | 153 MB | 0.10% |
| Quickshell, the full ~/.config/quickshell config | 135 MB (166 MB live on Niri) | 243 MB | 0.27% |
| GTK4 one-clock bar (`gtkmin`), default renderer (Vulkan) | 25 MB | 83 MB | 0.07% |
| `gtkmin`, `GSK_RENDERER=ngl` | 49 MB | 123 MB | 0.03% |
| `gtkmin`, `GSK_RENDERER=cairo` | 16 MB | 47 MB | 0.03% |

**GTK4 baseline (#6, 2 Dec 2026).** `tools/bench/gtkmin` is the GTK4 counterpart of `qsmin`: a
32 px gtk4-layer-shell bar per output with a clock label, release build, GTK 4.24.2. It starts at
25 MB PSS, well under the Quickshell one-clock bar (64 MB), which leaves most of R9's 60–150 MB for
widgets, services and Lua. The default run matches the Vulkan one (same PSS, RSS and thread
count), so Vulkan is GTK's pick here and the sensible default. Cairo is the
low-memory option: 16 MB, at the cost of CPU rendering. NGL costs twice Vulkan for nothing in return.

A second output adds under 1 MB with either Vulkan or Cairo (25 → 25 MB and 16 → 16 MB PSS with
`WLR_HEADLESS_OUTPUTS=2`; two layer surfaces confirmed). GPU buffers don't show in PSS, so the
real per-monitor cost under Vulkan is mostly in VRAM.

These are headless figures, which run low: the full Quickshell config measured 135 MB headless and
166 MB live on Niri. Re-measure the final candidate live. Ironbar (the closest existing Rust + GTK4
+ Lua bar) wasn't measured: building it needs dbus, PulseAudio, LuaJIT, libinput and systemd dev
packages, and Lunebar's own phase 1 bar will give the real number.

`measure.sh` was fixed alongside: it now walks grandchildren, counts CPU of children that exited
during the sample (the root's `cutime`/`cstime`), and checks the right PID for "exited early". The
old script checked `<pid>2` because of a missing space, so its early-exit test was unreliable.
Figures above the GTK rows were taken with the old script, so they may undercount bars that spawn
helpers: grandchildren weren't counted, and neither was CPU of children that exited mid-sample.

Ashell documents 100–300 MB RSS: its own heap is ~3.5 MB, and the rest is fonts and wgpu.
Source: https://malpenzibo.github.io/ashell/dev-guide/architecture/known-limitations.html

Target for Lunebar (R9): 60–150 MB PSS, idle CPU under 1%.

## Lua costs (#12, 2 Dec 2026)

mlua 0.12 with vendored Lua 5.4, release build, on the author's desktop. Reproduce with
`spikes/lua-costs` (`cargo run --release --bin calls`, `ha`, `gc`). The figures are loops of
hundreds of thousands of calls, so they show cost per call, not a real config's total.

**Calls and conversions** (`calls`):

| Operation | Cost |
| --- | --- |
| Lua → Lua function call, for comparison | 15 ns |
| Lua → Rust function call (int in, int out; string argument) | 33 ns; 92 ns |
| Lua → Rust method on userdata (`sig:get()`) | 56 ns |
| Rust → Lua function call | 65 ns |
| Rust string → Lua: 17 bytes; 1 KB | 51 ns; 217 ns |
| New coroutine plus resume (once per callback) | 372 ns |
| Home Assistant diff message, 253 B of JSON → Lua table (parse 1.6 µs included) | 6.2 µs |
| Lua table → JSON value (sending) | 7.4 µs |
| GitHub notifications page, 33 KB, 50 items → Lua tables | 457 µs |
| The same page with 4 fields per item picked out in Rust first | 257 µs |
| Lua: copying an entity map of 10; 100; 2000 entries | 1.4 µs; 9 µs; 205 µs |

Crossing between Lua and Rust costs about as much as a few Lua calls; converting data is what
costs. Picking fields in Rust before conversion halves a large payload, which on a 2-minute poll
saves a quarter of a millisecond: not worth a declarative extraction language.

**A Home Assistant service in Lua** (`ha`). The Quickshell config watches 42 entities named in its
settings, plus every `light.*` and `update.*` entity (counts that live in Home Assistant; about 100
assumed), so about 150. The benchmark doubles that. Each event is a realistic `subscribe_trigger`
message (1,245 B: from and to states, attributes, context), parsed, converted, and folded into a
`{ entity_id = state }` map that is copied with one entry replaced, as the Quickshell service does:

| Entities | Per event | At 20 events/s | At 200 events/s |
| --- | --- | --- | --- |
| 150 | 31 µs | 0.06% of a core | 0.6% |
| 300 | 47 µs | 0.09% | 0.9% |
| 600 | 76 µs | 0.15% | 1.5% |

Those entities produce well under 20 changes a second. One event uses 0.3% of a 60 Hz frame.

**Garbage-collection pauses** (`gc`). A live heap of small tables, then 50,000 calls of an HA-style
callback (copy a 300-entry map, build a message table), timing the worst one:

| Live heap | Full collect | Worst callback, incremental | Worst callback, generational |
| --- | --- | --- | --- |
| 2 MB | 0.3 ms | 0.45 ms | 0.8 ms |
| 10 MB | 2.3 ms | 1.8 ms | 6.7 ms |
| 50 MB | 27 ms | 3.3 ms | 43 ms |

Generational mode's major collections pause for whole frames on larger heaps; incremental mode
stays under a quarter of a frame. A bar config's heap should be a few MB (the benchmark VM held
40 KB after a collection).

## Compositor protocol support

Raw global lists are in `protocols/`:
- Niri 26.04: `wayland-info`, run live
- Sway 1.12: `wayland-info`, run headless
- Hyprland 0.57.2: from its source at the v0.57.2 tag
- River 0.5: from its source

Facts that matter for the capability design (R11):

| Capability | Hyprland | Niri | Sway | River 0.5 |
|---|---|---|---|---|
| wlr-layer-shell | yes | yes | yes | only if the window manager allows it |
| ext-workspace-v1 | yes | yes | yes | no |
| wlr-foreign-toplevel / ext-foreign-toplevel-list | yes | yes | yes | yes |
| Window capture (ext-image-copy-capture + toplevel source) | yes | **no** | yes | yes |
| Focus grab (hyprland-focus-grab) | yes | **no** | no | no |
| ext-background-effect (blur) | yes | yes | **no** | no |
| ext-session-lock, idle-notify, idle-inhibit, data-control | yes | yes | yes | yes |

No standard protocol covers keyboard layout, modes/submaps, or per-workspace window order. Those
always need compositor IPC.

## River 0.4+ (in case it's ever a target)

- Since 0.4, the window manager is a separate process speaking `river-window-management-v1`;
  River itself only composites.
- Bars appear only if the chosen window manager implements `river-layer-shell-v1`.
- `river-status` was dropped, so Waybar's `river/*` modules work only with river-classic (0.3).
- Workspaces and tags depend on the window manager; there's no ext-workspace.
- Repo: https://codeberg.org/river/river · window-manager list: https://codeberg.org/river/wiki

## Upstream repos studied

Waybar, Ironbar, Ashell, Wayle (+ wayle-services), nwg-panel, sfwbar, Quickshell, AGS, Astal, Eww,
Fabric, Ignis, Hyprland, River. Links are in the comparison page. Ashell is the closest Rust
reference for its services layer: `crates/ashell-services`, including libpulse on its own thread.
Ironbar is the closest GTK4 + Rust reference, including its Lua API and its popups.
