# Lunebar

A Wayland status bar written in Rust with GTK4. You configure it in Lua, style it with GTK CSS, and
write custom widgets in Lua that run inside the bar.

> **Status:** design phase. There's no code yet.

## Goals

- **A bar you configure, not a framework you program.** Standard widgets work out of the box:
  workspaces, focused window, taskbar, tray, clock and calendar, audio, network, Bluetooth, battery,
  power profile, media, system stats, brightness (including DDC/CI), stay awake and quick settings.
- **Rich dropdowns:** anchored panels with sliders, toggles, live lists and text input.
- **Custom widgets in Lua, run in-process:** timers, file watches, sockets, HTTP and D-Bus, with no
  shell subprocess on every tick. Built-in widgets use the same API.
- **Real CSS theming:** GTK CSS with `@define-color` palettes (matugen-friendly) and hot reload.

## Compositors

| Compositor | Support |
|---|---|
| Hyprland | First target |
| Niri | Second, with fallbacks where protocols are missing |
| Sway | Third, through i3 IPC. Headless Sway is also the CI compositor. |
| Others | A generic backend through `ext-workspace` and `foreign-toplevel` |

Widgets check what the compositor can do, not which compositor it is, and degrade when a feature is
missing.

## Configuration sketch

`~/.config/lunebar/init.lua` is the entry point and may `require` other files. Every loaded file and
stylesheet is hot-reloaded.

```lua
local bar = require("bar")
local w = bar.widgets

return {
  bars = { {
    output = "*", position = "top", height = 32,
    left   = { w.workspaces {}, w.focused_window { max_chars = 50 } },
    center = { w.clock { format = "%a %d %b  %H:%M", dropdown = "calendar" } },
    right  = { w.tray {}, w.volume { dropdown = "mixer" }, w.network { dropdown = "wifi" }, w.battery {} },
  } },
  style = { "style.css", "~/.cache/matugen/colors.css" },
}
```

The API is a draft and will change before 1.0.

## Out of scope

Lunebar is only a bar. Use separate programs for the lock screen (hyprlock), idle (hypridle),
notifications (swaync), the polkit agent, the launcher, clipboard history (cliphist + fuzzel) and
volume/brightness OSD (swayosd).

## Development

One-time setup on Fedora:

```sh
sudo dnf install rustup lua-language-server pre-commit   # lua-language-server is in Terra
rustup-init -y                                           # then open a new shell
rustup toolchain install                                 # in the repo: installs the pinned toolchain
pre-commit install                                       # pre-commit and pre-push hooks
```

The hooks run rustfmt, clippy, StyLua, lua-language-server checks, shellcheck and typos, and refuse
pushes to `main`. Work on a branch and open a pull request; [CONTRIBUTING.md](CONTRIBUTING.md) covers
the workflow, labels and milestones.

## Repository layout

- `docs/research/`: a comparison of Wayland bars, measurements, and per-compositor protocol lists
- `tools/bench/`: runs a bar in headless Sway and measures its memory and CPU
- `tools/protoscan.sh`: finds which Wayland protocols a bar's source code binds
- `AGENTS.md`: decisions so far and notes for coding agents

## License

MIT. See [LICENSE](LICENSE).
