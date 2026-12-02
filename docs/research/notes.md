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
