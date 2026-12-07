# Research notes

Findings from the research session (2 Dec 2026) that aren't in the design doc. The comparison page
`wayland-bar-comparison.html` holds the rest: per-project profiles, scorecard, protocol matrix, and
which of the Quickshell config's features other bars can replicate.

## Name: Lunebar

*Lune* is French for "moon". Checked on 2 Dec 2026:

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

**GTK4 baseline (#6, 2 Dec 2026).** `gtkmin` is the GTK4 counterpart of `qsmin`, the Quickshell
one-clock bar. #137 removed both; the sources are
[`gtkmin.vala`](https://github.com/ankurs47/lunebar/blob/a95952e/tools/bench/gtkmin/gtkmin.vala) and
[`shell.qml`](https://github.com/ankurs47/lunebar/blob/a95952e/tools/bench/qsmin/shell.qml). `gtkmin` is a
32 px gtk4-layer-shell bar per output with a clock label, release build, GTK 4.24.2. It starts at
25 MB PSS, well under the Quickshell one-clock bar (64 MB), which leaves most of R9's 60–150 MB for
widgets, services and the script runtime. The default run matches the Vulkan one (same PSS, RSS and thread
count), so Vulkan is GTK's pick here and the sensible default. Cairo is the
low-memory option: 16 MB, at the cost of CPU rendering. NGL costs twice Vulkan for nothing in return.

A second output adds under 1 MB with either Vulkan or Cairo (25 → 25 MB and 16 → 16 MB PSS with
`WLR_HEADLESS_OUTPUTS=2`; two layer surfaces confirmed). GPU buffers don't show in PSS, so the
real per-monitor cost under Vulkan is mostly in VRAM.

These are headless figures, which run low: the full Quickshell config measured 135 MB headless and
166 MB live on Niri. Re-measure the final candidate live. Ironbar (the closest existing GTK4 bar
with in-process scripting) wasn't measured: building it needs dbus, PulseAudio, libinput and
systemd dev packages, and Lunebar's own phase 1 bar will give the real number.

`measure.sh` was fixed alongside: it now walks grandchildren, counts CPU of children that exited
during the sample (the root's `cutime`/`cstime`), and checks the right PID for "exited early". The
old script checked `<pid>2` because of a missing space, so its early-exit test was unreliable.
Figures above the GTK rows were taken with the old script, so they may undercount bars that spawn
helpers: grandchildren weren't counted, and neither was CPU of children that exited mid-sample.

Ashell documents 100–300 MB RSS: its own heap is ~3.5 MB, and the rest is fonts and wgpu.
Source: https://malpenzibo.github.io/ashell/dev-guide/architecture/known-limitations.html

Target for Lunebar (R9): 60–150 MB PSS, idle CPU under 1%.

## Runtime measurements (#12, Dec 2026)

Measured on the author's desktop (Fedora 45, GTK 4.24, GJS 1.90.2, Python 3.15, Vala 0.56). GTK
figures come from headless Sway via `tools/bench`, and run 20–25% low on memory compared with a
live session. Sources, removed in #137:
[`spikes/language-choice/`](https://github.com/ankurs47/lunebar/tree/a95952e/spikes/language-choice)
and [`spikes/gjs/`](https://github.com/ankurs47/lunebar/tree/a95952e/spikes/gjs).

**One-clock bar** (a 32 px layer-shell bar with a clock, the `gtkmin` setup in each language):

| Bar | PSS | RSS | Idle CPU |
| --- | --- | --- | --- |
| C | 25 MB | 82 MB | 0.03% |
| C++, GTK's C API | 25 MB | 83 MB | 0.03% |
| C++, gtkmm | 33 MB | 91 MB | 0.07% |
| Vala | 25 MB | 83 MB | 0.07% |
| Zig (GTK functions declared by hand) | 28 MB | 86 MB | 0.03% |
| Python (PyGObject) | 41 MB | 105 MB | 0.07% |
| GJS | 45 MB | 105 MB | 0.10% |

gtkmm's 8 MB is its six wrapper libraries. Optimisation flags barely matter: the memory is shared
GTK libraries.

**Script engines** (the same workload in each; best of 5):

| | GJS | Python 3.15 | goja (Go) |
| --- | --- | --- | --- |
| `fib(30)` | 10 ms | 105 ms | 454 ms |
| Copying a 300-entry map 5,000× | 33 ms | 69 ms (7 ms with `{**d}`) | 748 ms |
| Building 200k strings | 30 ms | 47 ms | 226 ms |
| Closures over a 1,000-item list | 6 ms | 235 ms | 1,792 ms |
| Home Assistant event, 300 entities (parse 1.2 KB, update a map) | 10.6 µs | 9.5 µs | 173 µs |

At 20 events a second the Home Assistant event costs about 0.02% of a core in GJS. The Quickshell
config watches about 150 entities (42 named in its settings, plus every `light.*` and `update.*`
entity); 300 is double that.

**Calling the host from scripts** (through GObject introspection):

| | GJS | PyGObject |
| --- | --- | --- |
| Call into a Vala library function | 421 ns | 427 ns |
| GLib function call | 220 ns | 1,577 ns |
| GObject property set | 389 ns | 1,216 ns |
| Vala signal delivered to a script handler | 2.1 µs | 1.8 µs |
| `Gtk.Label.set_text` | 1.4 µs | 1.55 µs |

**Python's GIL.** A 10 ms GLib timer on the GTK thread, timed while a worker thread runs for 3 s:
idle, worst extra delay 0.7 ms; blocking I/O (subprocesses, sleeps) 0.1 ms; `json.loads` of 40 KB
nonstop 11 ms; pure Python computation nonstop 15 ms. Threads waiting on I/O release the GIL;
threads that compute steal the GTK thread's turn in about 5 ms slices.

**Vala's service stack.** libsoup 3: first request 9.4 ms (setup plus connection), then 170 µs per
keep-alive request of 1.1 KB and 224 µs for 36 KB, against a local server. D-Bus on the system bus:
first proxy 1.4 ms, another 0.6 ms, a cached property read 0.1 µs, a `Properties.Get` or method
round trip 131–142 µs. JSON: json-glib takes 32 µs for a 1.1 KB event and 822 µs for a 36 KB page;
yyjson takes 0.6 µs for the same event.

**Embedded GJS reload.** A fresh `GjsContext` per reload fails from the second one on (`Type name
NonTemplateBuilderScope is already registered`: GJS's GTK overrides register a GObject type, which
can't be unregistered). One long-lived context re-importing the config as a new ES module: about
6 ms per reload; RSS rises to about 150 MB in the first 50 reloads, then about 9 KB per reload
(153 MB after 400); timers the old generation didn't remove keep firing. Hence restart-on-change.

**GJS: floating-point returns from JS-implemented vfuncs.** `Gdk.Paintable.get_intrinsic_aspect_ratio`
implemented in JS returning 1.5 reaches C as 5e-324 (the bits of the integer 1); the same for Vala
interface methods and property getters. `set_ffi_arg()` in `gi/function.cpp` stores floating-point
results through an integer `ffi_arg`; the code is unchanged from 1.66 to `master`. Out-parameters
and property reads by name are unaffected. Reproduction and a drafted issue were in
[`spikes/gjs/double-return-bug/`](https://github.com/ankurs47/lunebar/tree/a95952e/spikes/gjs/double-return-bug), removed in #137.

**Zig 0.16's C importer** (Aro, not Clang) can't translate GLib headers: a macro expanding to two
`_Pragma` operators in a row (GLib's `G_GNUC_BEGIN_IGNORE_DEPRECATIONS`) fails with "unknown type
name 'pragma'". Minimal headers were in
[`spikes/language-choice/zig-cimport/`](https://github.com/ankurs47/lunebar/tree/a95952e/spikes/language-choice/zig-cimport),
removed in #137.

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
Fabric, Ignis, Hyprland, River. Links are in the comparison page. Ashell's services layer
(`crates/ashell-services`, including libpulse on its own thread), Ironbar's popups and scripting
API, and Astal's GObject service libraries (battery, network, Bluetooth, MPRIS, tray, WirePlumber)
are the closest references for Lunebar's services.
