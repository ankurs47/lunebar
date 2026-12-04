# Lunebar: design for a CSS-themed, scriptable Wayland bar

Status: design phase, no code yet. This folder is the source of truth for decisions; spike results
and follow-ups live in GitHub issues.

| File | Covers |
| --- | --- |
| [README.md](README.md) | Context, goals and non-goals, companion programs, requirements, the choice of stack |
| [language.md](language.md) | The stack decision: Rust core, JavaScript (QuickJS-ng) config, a swappable engine; what was compared, the spikes behind it, and the first Vala + GJS stack |
| [architecture.md](architecture.md) | Process and threading model, the script runtime, reload and errors, dependencies, capabilities, memory baseline, source layout, backend and service base classes, thread pool, tests per layer |
| [config.md](config.md) | `init.js` and the config schema: bars and output matching, sections, groups and collapse, built-in widget options, splitting files, per-host overrides and `bar.merge`, validation and `lunebar check`, editor support |
| [api.md](api.md) | The JS API: naming, widget syntax (blueprints, components), reactivity, polling, network, processes, D-Bus, secrets, and services in JS |
| [services.md](services.md) | Services: conventions, sync and async methods, lazy start, missing services, each service's properties and methods, and custom services in JS |
| [capabilities.md](capabilities.md) | Compositor capabilities (R11): the set and each backend's support, static probing, fallbacks per widget, blur, testing the degraded paths |
| [widgets.md](widgets.md) | Widget primitives: common props, the catalogue, v1 or later |
| [builtins.md](builtins.md) | The built-in widgets (R6): what each shows, options, state classes, actions, dropdown, needs, icons |
| [dropdowns.md](dropdowns.md) | Dropdowns: declaring them, behaviour, sizing, sub-views, keyboard, IPC; popovers on every compositor |
| [icons.md](icons.md) | Embedded icons and `bar.icon`, Nerd Font glyphs as an opt-in style, app icons, overrides and lookup order |
| [ipc.md](ipc.md) | The CLI (`lunebar`, `check`, `init`, `msg`), the socket and its protocol, `bar.ipc.on`, single instance, restarts and signals, bar visibility |
| [diagnostics.md](diagnostics.md) | Errors, logging and diagnostics: the log and its levels, `console` from JS, the `w.errors` widget, slow callbacks and the watchdog, `lunebar msg errors`/`stats`/`log`/`heap` |
| [theming.md](theming.md) | GTK CSS: the theme and provider layers, the palette as custom properties, light and dark, classes and the node tree, the base stylesheet, GTK CSS's limits, and what belongs in the config versus CSS |
| [plan.md](plan.md) | Effort, phases and milestones, CI, risks |

## Context and goals

Build a Wayland bar that combines a ready-made bar's standard widgets with a framework's freedom: CSS theming, rich dropdowns, and custom widgets whose code runs inside the bar. No existing project offers all of these. Ashell and Wayle have rich dropdowns but only subprocess-based custom modules and no CSS. Ironbar has CSS and popups but weak Niri support and script-driven data. Quickshell has everything except CSS and built-in standard widgets.

**Goals**

- A bar people install and configure, not a framework they program from scratch
- Standard widgets that work out of the box on Hyprland first, then Niri
- Custom widgets and data sources written in the config, running in-process
- Real CSS for styling, with hot reload

**Non-goals**

- Lock screen, idle management, notification daemon, polkit agent, launcher: separate programs
- X11 support
- Window thumbnails in v1. Deferred: they need capture protocols GTK doesn't bind, full-size buffers (about 14 MB per 2560×1440 window), and Niri has no window capture. The `window_capture` capability stays in R11 so they can be added later without an API change.
- A visual settings app: configuration is files only (`init.js` and CSS)

**Companion programs.** What the Quickshell config does today that Lunebar leaves to separate programs. Each works on Hyprland, Niri and Sway; matugen templates keep their colours in step with the bar.

| Feature | Program | Notes |
| --- | --- | --- |
| Lock screen | hyprlock (or swaylock, gtklock) | ext-session-lock |
| Idle dim, lock, screen-off | hypridle (or swayidle) | ext-idle-notify |
| Polkit prompt | hyprpolkitagent (or polkit-gnome) |  |
| Notifications: toasts and history | swaync (or mako) | Lunebar ships a bell widget for it (below) |
| Clipboard history with filter | cliphist + fuzzel | data-control |
| Launcher | fuzzel (or walker) |  |
| Volume and brightness OSD | swayosd | Bound to the media keys in the compositor config; the bar never invokes it |

Stays in Lunebar:

- **Notification bell:** a shipped JS widget that reads swaync's state stream (`swaync-client --subscribe-waybar`: unread count, do-not-disturb) and opens swaync's panel on click.
- **Screenshot and power menus:** example JS widgets that run `grim`/`slurp`, `niri msg` or `hyprctl` through `bar.process`.
- **Volume and brightness from the bar:** levels are set directly (libpulse, logind, ddcutil) with no OSD, since the widget already shows the level. Keyboard changes made through swayosd show up through service events: libpulse events for volume; udev change events for the backlight with a 1–2 s poll as fallback; DDC/CI polled only while the brightness dropdown is open, otherwise about every 30 s (each read takes about 0.3 s).

## Requirements

The hardest requirement is in-process custom widgets: the config must contain real code, so the bar needs an embedded scripting language.

| # | Requirement | What it means in practice | Priority |
| --- | --- | --- | --- |
| R1 | Rich CSS theming | Selectors, classes, states (`:hover`, `.alert`), transitions, palette variables, hot reload | Must |
| R2 | Rich dropdowns and popovers | Anchored panels with sliders, toggles, live lists; close on outside click. Text input and keyboard navigation come later (#70) | Must |
| R3 | Dynamic and graphic content | Sparklines, graphs, images (album art), progress bars, animations | Must |
| R4 | Custom widgets | Defined in the config: bar view and dropdown, composed from the same primitives as built-ins | Must |
| R5 | In-process polling and services | Timers, file watches, sockets, HTTP and D-Bus from config code, with no shell subprocess per tick | Must |
| R6 | Built-in standard widgets | Workspaces, focused window, taskbar, tray, clock and calendar, audio, network, Bluetooth, battery, power profile, media, system stats, brightness (laptop backlight via logind, external monitors via DDC/CI), stay awake (idle inhibit), quick settings panel | Must |
| R7 | Compositors | Hyprland at launch: it offers every protocol the design uses (blur included) and the richest IPC. Niri second, with the same popover dropdowns (verified in spike #5; see [dropdowns.md](dropdowns.md)). Sway third (popover dropdowns), through i3 IPC (modes, keyboard layout, window tree); generic fallback through `ext-workspace` and `foreign-toplevel` | Must (Hyprland); Should (Niri); Should (Sway) |
| R8 | Multi-monitor | One bar per output, per-output layout overrides | Must |
| R9 | Footprint | Idle CPU under 1%; RAM in the range of other GPU-rendered bars (roughly 60–150 MB) | Should |
| R10 | Packaging | Fedora COPR first, then distro packages | Should |
| R11 | Graceful degradation per compositor | Each backend (Hyprland, Niri, Sway, generic) reports what its compositor supports: workspaces, window list, window capture, blur, keyboard layout, modes. Widgets check these capabilities and fall back or hide a feature instead of failing: plain transparency without blur. Unknown compositors get the generic backend (ext-workspace, foreign-toplevel). Capabilities are visible to config code as `bar.caps`, so custom widgets can degrade the same way. The set is in [capabilities.md](capabilities.md). | Must |

## Options considered

**Decision: Rust + GTK4 (gtk4-rs), with configs and custom code in JavaScript run by QuickJS-ng, as a standalone product. Lunebar is not built on Quickshell**. It was first built in Vala + GJS and ported in #134. The reasons, the measurements and the spikes are in [language.md](language.md). Licence: MIT. MIT code may be reused with attribution, GPL code (Ashell) only read; LGPL libraries such as Astal can be linked. GTK4 is the only toolkit that meets R1 (real CSS) and R2 (native popovers) together.

| Option | CSS (R1) | Popovers (R2) | In-process user code (R5) | Effort | Verdict |
| --- | --- | --- | --- | --- | --- |
| Rust + GTK4 + QuickJS-ng | Yes, GTK CSS | Native `GtkPopover` | JavaScript via QuickJS-ng, bindings over a handle bridge | 6–9 months to parity | **Chosen** (see [language.md](language.md)) |
| Vala + GTK4 + GJS | Yes, GTK CSS | Native `GtkPopover` | JavaScript via GJS, bindings from introspection | 6–9 months to parity | First stack; replaced for memory and in-process reload |
| Build on Quickshell (QML) | No; theme tokens instead | First-class `PopupWindow` | QML/JS | Weeks; the author's config already has about 30 widgets | **Rejected: Lunebar is a standalone product, and Quickshell has no CSS** |
| C++ / Qt from scratch | No | Yes | QML/JS | Highest | Rebuilds Quickshell without CSS |
| Iced (like Ashell) | No | No native popovers | Would need an embedded scripting language anyway | High | Fails R1, R2 |
| Web tech (Tauri/WebKitGTK) | Full web CSS | Yes | JavaScript | Medium | 150 MB+ RAM; awkward layer-shell and multi-monitor |
| Python + GTK4 (like Ignis) | Yes | Yes | Python | Medium | Fine personally; weaker as a long-running product |

GTK CSS isn't web CSS: there's no flexbox or grid. Layout lives in the config; looks live in CSS
(see [theming.md](theming.md)).
