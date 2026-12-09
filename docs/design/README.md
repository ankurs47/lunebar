# Lunebar design

The source of truth for decisions; follow-ups live in GitHub issues. Each file opens with a
**Decisions** list; read further only for the topic at hand (`rg -n '^##' <file>` lists sections).

| File | Covers |
| --- | --- |
| [architecture.md](architecture.md) | Process and threads, the JS engine and bridge, reload, dependencies, source layout, service base, tests |
| [config.md](config.md) | `init.js`, bars and outputs, sections and collapse, per-host overrides, validation, editor support |
| [api.md](api.md) | The JS API: widget syntax, reactivity, polling, network, processes, D-Bus, secrets, services in JS |
| [public-api-spec.md](public-api-spec.md) | Proposed: the public API's next shape (#195 Part 2) and porting the built-ins to it |
| [services.md](services.md) | Service conventions, lifecycle and feeds, each built-in service, custom services |
| [capabilities.md](capabilities.md) | Compositor capabilities: the set per backend, fallbacks, blur |
| [widgets.md](widgets.md) | Widget primitives and common props |
| [builtins.md](builtins.md) | The built-in widgets: options, classes, actions, dropdowns |
| [dropdowns.md](dropdowns.md) | Declaring dropdowns, behaviour, sizing, keyboard, IPC, popovers |
| [icons.md](icons.md) | The embedded icon set, `bar.icon`, Nerd Font glyphs, app icons |
| [ipc.md](ipc.md) | The CLI, the socket protocol, `bar.ipc.on`, single instance, signals |
| [diagnostics.md](diagnostics.md) | The log, `console`, the error widget, the watchdog, inspection commands |
| [theming.md](theming.md) | GTK CSS layers, themes, palette tokens, light and dark, classes |

## Goals

A bar people install and configure, not a framework they program: standard widgets that work out
of the box, custom widgets and data sources written in the config and run in-process, real CSS with
hot reload. Hyprland first, then Niri, then Sway.

**Non-goals:** lock screen, idle, notification daemon, polkit agent, launcher, clipboard history and
OSD (separate programs: hyprlock, hypridle, swaync, hyprpolkitagent, fuzzel, cliphist, swayosd); X11;
window thumbnails (`caps.window_capture` keeps room for them); a settings app.

Stays in Lunebar: a notification bell over swaync's state stream, example power and screenshot
menus, and setting volume and brightness directly (no OSD).

## Requirements

| # | Requirement | Priority |
| --- | --- | --- |
| R1 | CSS theming: selectors, state classes, transitions, palette variables, hot reload | Must |
| R2 | Dropdowns: anchored panels with sliders, toggles, live lists; close on outside click (text input later, #70) | Must |
| R3 | Graphs, images, progress bars, animation | Must |
| R4 | Custom widgets from the same primitives as built-ins | Must |
| R5 | Timers, file watches, sockets, HTTP and D-Bus from config code, no subprocess per tick | Must |
| R6 | Built-in standard widgets ([builtins.md](builtins.md)) | Must |
| R7 | Hyprland (Must); Niri and Sway (Should); a generic backend over `ext-workspace` and `foreign-toplevel` | Must/Should |
| R8 | One bar per output, per-output layouts, hotplug | Must |
| R9 | Idle CPU under 1%; RAM within 60–150 MB | Should |
| R10 | Fedora COPR, then distro packages | Should |
| R11 | Per-compositor degradation through capabilities ([capabilities.md](capabilities.md)) | Must |

## Stack

**Decisions**

- Rust + GTK4 (gtk4-rs, gtk4-layer-shell); configs, custom widgets and custom services in
  JavaScript run by QuickJS-ng through `rquickjs`. Built-in services are Rust; built-in widgets are
  JS on the public API. Standalone: not built on Quickshell. MIT licence.
- GTK4 is the only toolkit with both real CSS (R1) and native popovers (R2).
- The engine sits behind one trait in `src/engine/` ([architecture.md](architecture.md#the-js-engine)).

**Why QuickJS-ng.** The author writes JS daily; the engine is about 2 MB and an idle bar 23 MiB PSS;
a fresh runtime costs about 1 ms, so config edits rebuild it in process; one binary with GTK as the
only runtime dependency; Rust's `Send` rules enforce "only the main thread touches what JS sees".
A signal update reaching a label takes 3.7 µs and a host call about 110 ns
(`docs/research/js-engine-benchmarks.md`).

**Costs accepted:** hand-written bindings (kept short by the bridge), the generator rule for code
that waits ([api.md](api.md#generators)), re-entry queueing in the bridge, slow cold Rust builds.

| Rejected | Why |
| --- | --- |
| Quickshell (QML) | No CSS; Lunebar is a standalone product |
| V8 | 48 MB binary, prebuilt static library distros forbid |
| JavaScriptCore | Most memory (37 MB engine); LGPL WebKitGTK |
| Boa | Slower than QuickJS-ng everywhere, 13 MB binary |
| Iced, Qt | No CSS (Iced: no native popovers either) |
| Tauri / WebKitGTK | 150 MB+ RAM; awkward layer-shell |
| TOML or other declarative configs | Cap flexibility; need a second language for logic |
