# Lunebar

**A Wayland status bar configured in JavaScript and styled with CSS.**

Lunebar is written in Rust with GTK4 and embeds a JavaScript engine (QuickJS-ng). Standard widgets
work out of the box; custom widgets, dropdowns and data sources are JavaScript running inside the
bar.

[![CI](https://github.com/ankurs47/lunebar/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/ankurs47/lunebar/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

> **Status:** early. Bars per output, widget primitives, CSS theming and in-process config reload
> work; built-in widgets and services are still landing. The API will change before 1.0.

## Why

A status bar should be config, not a program: pick the standard widgets, lay them out, and move on.
When a widget doesn't exist, write it in the same language as the config, with the same primitives
the built-ins use. And it should look right: real CSS, not theme variables bolted onto a widget
toolkit.

## What it does

- **A bar you configure.** Built-in widgets cover workspaces, the focused window, taskbar, tray,
  clock and calendar, weather, audio, network, Bluetooth, battery, power profiles, media, system
  stats, brightness (backlight and DDC/CI), notifications and more.
- **Rich dropdowns.** Anchored panels with sliders, toggles and live lists, styled with the same
  CSS as the bar.
- **Custom widgets and services in JavaScript, in process.** Timers, file watches, sockets, HTTP,
  WebSockets and D-Bus through a friendly API, with no shell subprocess on every tick. Built-in
  widgets use the same API.
- **Real CSS theming.** GTK CSS with custom-property palettes and hot reload, matugen-friendly.
- **Compositor-aware, not compositor-named.** Widgets check what the compositor can do and degrade
  gracefully, so a new compositor needs only a backend.

## Compositors

| Compositor | Support |
| --- | --- |
| Hyprland | First target, through its IPC sockets |
| Niri | Second, with fallbacks where protocols are missing |
| Sway | Third, through i3 IPC |
| Others | A generic backend through `ext-workspace` and `foreign-toplevel` |

## Configuration

`~/.config/lunebar/init.js` is the entry point and may `import` other files. The config reloads in
process when any loaded file changes; stylesheets reload in place.

```js
import { w } from 'lunebar';

export default {
    bars: {
        main: {
            output: '*', position: 'top',
            left:   [w.workspaces(), w.focused_window({ max_chars: 50 })],
            center: [w.clock({ format: '%a %d %b  %H:%M' })],
            right:  [w.tray(), w.volume(), w.network(), w.battery()],
        },
    },
    theme: 'nord',
};
```

The [docs](https://ankurs47.github.io/lunebar/) cover installation, configuration, the API, the
built-in widgets, services and theming (source in `docs/`).

## Out of scope

Lunebar is only a bar. Use separate programs for the lock screen (hyprlock), idle (hypridle),
notifications (swaync), the polkit agent, the launcher, clipboard history (cliphist + fuzzel) and
volume/brightness OSD (swayosd).

## Building

Requires Rust and GTK 4.20 or later with gtk4-layer-shell 1.3. On Fedora:

```sh
sudo dnf install rustup gcc gtk4-devel gtk4-layer-shell-devel pulseaudio-libs-devel dbus-daemon
rustup-init -y    # the toolchain in rust-toolchain.toml installs on first build
cargo build && cargo test
```

On Ubuntu, the package list is `tools/ci/apt-build.txt`. No test needs a desktop session: services
are tested against fakes and a private session bus.

## Contributing

Issues and pull requests are welcome. See [CONTRIBUTING.md](CONTRIBUTING.md) for the workflow;
design decisions live in [docs/design/](docs/design/README.md).

## License

MIT. See [LICENSE](LICENSE).
