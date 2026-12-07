# Lunebar

A Wayland status bar written in Rust with GTK4. You configure it in JavaScript, style it with GTK
CSS, and write custom widgets and services in JavaScript that run inside the bar (QuickJS-ng).

> **Status:** early. Bars per output, the widget primitives, CSS themes and in-process config
> reload work; the built-in widgets and services come next.

## Goals

- **A bar you configure, not a framework you program.** Standard widgets work out of the box:
  workspaces, focused window, taskbar, tray, clock and calendar, audio, network, Bluetooth, battery,
  power profile, media, system stats, brightness (including DDC/CI), stay awake and quick settings.
- **Rich dropdowns:** anchored panels with sliders, toggles, live lists and text input.
- **Custom widgets and services in JavaScript, run in-process:** timers, file watches, sockets,
  HTTP, WebSockets and D-Bus through a friendly API, with no shell subprocess on every tick.
  Built-in widgets use the same API.
- **Real CSS theming:** GTK CSS with `@define-color` palettes (matugen-friendly).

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

`~/.config/lunebar/init.js` is the entry point and may `import` other files. The bar restarts when
any loaded file changes; stylesheets reload in place.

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
    style: ['style.css'],   // style.css can @import matugen's colors
};
```

The API is a draft and will change before 1.0.

## Out of scope

Lunebar is only a bar. Use separate programs for the lock screen (hyprlock), idle (hypridle),
notifications (swaync), the polkit agent, the launcher, clipboard history (cliphist + fuzzel) and
volume/brightness OSD (swayosd).

## Development

One-time setup on Fedora (GTK 4.20 and gtk4-layer-shell 1.3 or later):

```sh
sudo dnf install rustup gcc gtk4-devel gtk4-layer-shell-devel pulseaudio-libs-devel dbus-daemon \
    pre-commit
rustup-init -y              # the toolchain in rust-toolchain.toml installs on first build
pre-commit install          # pre-commit and pre-push hooks
```

On Ubuntu, the packages are in `tools/ci/apt-build.txt`. The headless Sway smoke and perf tests
also need `sway grim jq bc valgrind` (`tools/ci/apt-smoke.txt`), and the AddressSanitizer run a
nightly toolchain (`rustup toolchain install nightly`). Node is not needed: pre-commit installs
tsc, Biome and the other hooks' tools itself. No test needs a running desktop session: services
are tested against fakes and a private session bus.

Build and test with `cargo build && cargo test`; `cargo clippy --all-targets -- -D warnings` is the
lint CI runs. The hooks run rustfmt, tsc over the JS layer's JSDoc types, Biome (JS and JSON),
shellcheck, typos and gitleaks (secrets), and refuse pushes to `main`. Work on a branch and open a pull request;
[CONTRIBUTING.md](CONTRIBUTING.md) covers the workflow, labels and milestones.

## Repository layout

- `src/`: the bar (Rust); `js/`: its JavaScript layer, built-in widgets and default config
- `docs/design/`: the design, one file per topic
- `docs/research/`: a comparison of Wayland bars, measurements, and per-compositor protocol lists
- `spikes/`: experiments behind the design decisions
- `tools/bench/`: runs a bar in headless Sway and measures its memory and CPU
- `tools/protoscan.sh`: finds which Wayland protocols a bar's source code binds
- `AGENTS.md`: decisions so far and notes for coding agents

## License

MIT. See [LICENSE](LICENSE).
