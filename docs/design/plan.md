# Plan

## Effort and milestones

For one experienced developer: about 8 weeks to a daily-drivable bar, and 6 to 9 months to a 1.0 with a frozen Lua API. These are rough estimates; Ashell and Ironbar took 3 to 4 years and 80 to 100 contributors to reach their current state.

| Workstream | Estimate (weeks) | Notes |
| --- | --- | --- |
| Core: bars per output, module registry, config and CSS hot reload | 2–3 |  |
| Dropdown system: anchoring, dismissal, keyboard focus | 2–3 | Popovers on every compositor (spike #5); no overlay path |
| Lua runtime and widget API | 4–6 | The hardest part to get right |
| Compositor backends: Hyprland first, then Niri, then Sway | 3–4 | Generic in phase 1 (for CI), Hyprland in phase 2, Niri in phase 3, Sway in phase 4 |
| Services: PipeWire, NetworkManager, BlueZ, UPower, MPRIS | 4–6 | Reuses crates (see Dependencies in [architecture.md](architecture.md)) |
| Tray: StatusNotifierItem + dbusmenu | 1–2 | Everyone underestimates it; the system-tray crate does the heavy lifting |
| Graphs, sparklines, images, calendar | 1–2 |  |
| App icons: app_id to icon lookup | 1 | Exact .desktop id, case-insensitive, StartupWMClass, reverse-DNS tail, generic; all `XDG_DATA_DIRS` incl. Flatpak; cached; Lua overrides (`icons = { ["^steam_app_"] = "steam" }`) |
| Monitors: matching and hotplug | 1 | output matches a connector or the monitor's model/description, since connector names change with docks; bars follow hotplug (R8) |
| Fullscreen handling | 0.5 | Compositor default; `hide_on_fullscreen` option via IPC, reported as a capability; IPC show/hide for keybinds. Default behaviour per compositor to verify |
| Editor support: LuaLS annotations, lunebar init and check | 1 | Annotations generated from the Rust API so they can't drift; init writes a starter config and .luarc.json; check validates a config without starting the bar |
| Docs, packaging, examples | ongoing |  |

```mermaid
---
title: Six phases, each ending in something runnable
config:
  flowchart:
    wrappingWidth: 400
---
flowchart TB
  p0["<b>0: Foundations</b><br/><small>Dev environment, CI, PR-only main<br/>Validation spikes<br/>Design brainstorms</small>"]
  g0{{"<small>CI green on an empty crate;<br/>main protected by a pre-push hook;<br/>every brainstorm decided</small>"}}
  p1["<b>1: Core runtime</b><br/><small>Bars per output, Lua runtime, async bridge<br/>Reactivity, first primitives, CSS<br/>Safe hot reload, generic backend, CLI/IPC</small>"]
  g1{{"<small>Lua-configured clock + workspaces bar<br/>runs on headless Sway in CI</small>"}}
  p2["<b>2: Hyprland daily driver</b><br/><small>Hyprland backend, dropdowns<br/>All standard widgets and services, tray<br/>Lua I/O APIs, LuaLS annotations</small>"]
  g2{{"<small>The author replaces the Quickshell bar<br/>on Hyprland, custom widgets ported</small>"}}
  p3["<b>3: Niri</b><br/><small>Niri backend<br/>Dropdowns are popovers, as on Hyprland</small>"]
  g3{{"<small>Daily-drivable on Niri</small>"}}
  p4["<b>4: Sway</b><br/><small>Sway backend through i3 IPC</small>"]
  g4{{"<small>Modes and keyboard layout<br/>work on Sway</small>"}}
  p5["<b>5: 1.0</b><br/><small>API freeze, lunebar init, example widgets<br/>Screenshot tests, docs, COPR<br/>Live performance check</small>"]
  g5{{"<small>1.0 released on COPR</small>"}}

  %% One row per phase: the phase, then its exit criterion. Rows link to rows so each keeps its
  %% own LR direction (Mermaid ignores a subgraph's direction when its nodes link outside it).
  subgraph r0[" "]
    direction LR
    p0 -- "&nbsp;done when&nbsp;" --> g0
  end
  subgraph r1[" "]
    direction LR
    p1 -- "&nbsp;done when&nbsp;" --> g1
  end
  subgraph r2[" "]
    direction LR
    p2 -- "&nbsp;done when&nbsp;" --> g2
  end
  subgraph r3[" "]
    direction LR
    p3 -- "&nbsp;done when&nbsp;" --> g3
  end
  subgraph r4[" "]
    direction LR
    p4 -- "&nbsp;done when&nbsp;" --> g4
  end
  subgraph r5[" "]
    direction LR
    p5 -- "&nbsp;done when&nbsp;" --> g5
  end
  r0 --> r1 --> r2 --> r3 --> r4 --> r5

  classDef main stroke-width:2px
  class p2 main
  classDef row fill:none,stroke:none
  class r0,r1,r2,r3,r4,r5 row
```

**CI from phase 1: headless Sway only.** Sway runs headless out of the box (`tools/bench/run.sh`), so CI runs the bar on it with the generic backend from the start. Sway's gaps are the same as Niri's (no blur); SwayFX users get blur from SwayFX's own config. The Hyprland and Niri backends are tested locally, on the author's machines, not in CI.

Spike #7 found both can run on a GPU-less runner, but only with workarounds not worth carrying (`spikes/headless-ci` has the scripts):

- Niri has no headless mode outside its own tests. It runs nested (winit) inside headless Sway with software GL. Ubuntu doesn't package it; the duxlabs PPA does, but the runner's apt reads only `amd64v3` indexes, so the `.deb`s have to be fetched by hand.
- Hyprland has no headless-only mode: Aquamarine needs a KMS device and a libseat session, and won't nest in Sway (it needs `xdg_wm_base` v6; Sway 1.12 has v5). On a runner it starts with the `vkms` kernel module and `seatd`, and `hyprctl` and layer-shell work, but screenshots hung (not investigated). Ubuntu's package is 0.53, far behind (0.57 here), and Hyprland advises against it.

- [ ] Smoke tests: the bar starts, its layer surface maps, workspaces update, config reload swaps cleanly
- [ ] CSS screenshot tests: `grim` captures the bar (headless Sway supports screencopy) and CI diffs it against reference images

## Implementation plan

Six phases, each a GitHub milestone with its issues ([milestones](https://github.com/ankurs47/lunebar/milestones)). Every phase ends with something runnable; Phase 0 settles the design questions before code depends on them.

| Phase | Goal | Exit criterion | Issues |
| --- | --- | --- | --- |
| 0: Foundations | Dev environment, CI, PR-only `main`, validation spikes, design brainstorms | CI green on an empty crate; `main` protected by a local pre-push hook (a server-side ruleset once the repo is public); every brainstorm decided and recorded in `docs/design/` | 19 |
| 1: Core runtime | Bars per output, Lua runtime and async bridge, reactivity, first primitives, CSS, safe hot reload, generic backend, CLI/IPC | A Lua-configured clock + workspaces bar runs on headless Sway in CI | 14 |
| 2: Hyprland daily driver | Hyprland backend, dropdowns, all standard widgets and services, tray, Lua I/O APIs, LuaLS annotations | The author replaces the Quickshell bar on Hyprland, custom widgets ported | 20 |
| 3: Niri | Niri backend; dropdowns are popovers, as on Hyprland | Daily-drivable on Niri | 3 |
| 4: Sway | Sway backend through i3 IPC | Modes and keyboard layout work on Sway | 1 |
| 5: 1.0 | API freeze, `lunebar init`, example widgets, screenshot tests, docs, COPR, live performance check | 1.0 released on COPR | 7 |

Labels: `type:*` (feature, brainstorm, spike, infra, test, docs), `area:*` (core, lua-api, widgets, dropdowns, services, tray, compositor, theming, perf, ci, dev-env, repo, packaging) and `compositor:*` (hyprland, niri, sway, generic).

## Risks and open questions

The biggest risk is the Lua API: once people write widgets against it, it's expensive to change.

| Risk | Impact | Mitigation |
| --- | --- | --- |
| Lua API churn breaks user configs | High | Version the API (`bar.api = 1`); dogfood it by writing every built-in widget in it before 1.0 |
| A compositor breaks popup grabs on layer-shell surfaces | Medium | Verified on Niri 26.04 and Hyprland 0.57.2 (spike #5); rerun spikes/popover-grab on new releases. Layer-shell overlays with a click-catcher remain the known fallback |
| Tray (StatusNotifierItem + dbusmenu) edge cases | Medium | Budget 2–3 weeks; test with Steam, Discord, nm-applet and Electron apps |
| Compositor IPC changes (Niri, Hyprland release often) | Medium | Thin backend trait; pin crate versions; test the Hyprland and Niri backends locally against new releases (CI runs only Sway, spike #7) |
| GTK4 memory per monitor | Low–medium | Measure early; one process, shared CSS provider |
| Lua code blocking the UI | Medium | Instruction-count hooks (Lua 5.4); callbacks run as coroutines, so HTTP and D-Bus never block the main loop; blocking standard-library calls made async in callbacks; incremental GC in idle time; warnings for callbacks over 8 ms and a main-loop watchdog (architecture.md, "Keeping the main loop responsive"). If custom services still stall it, a services VM on its own thread (about 4–6 weeks) |

**Open questions:** none at the moment.
