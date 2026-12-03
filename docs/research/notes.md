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
