# Lunebar

A Wayland status bar: Rust + GTK4 + embedded Lua, styled with GTK CSS. Standard widgets are built
in; custom widgets, dropdowns and data sources are written in Lua and run in-process.

Status: design phase, no code yet.

## Read first

- **Design docs (source of truth):** `docs/design/`, one file per topic; `docs/design/README.md`
  has goals, requirements and an index of the others. Read the relevant files before planning
  anything. When a decision changes, update them and this file in the same pull request. Diagrams
  are Mermaid blocks in the files. Everything else lives in GitHub issues (spike results, follow-ups) or Markdown in the
  repo; the old Claude Docs copy is retired and no longer updated.
- **Research:** `docs/research/wayland-bar-comparison.html` (bar and framework comparison,
  protocol matrix, which features other bars can replicate) and `docs/research/notes.md`
  (measurements, per-compositor protocol support, the name check, River). The comparison page is a
  snapshot from 2 Dec 2026; its recommendations (e.g. "stay on Quickshell") predate the decision to
  build Lunebar.
- **Raw protocol lists per compositor:** `docs/research/protocols/`
- **Reference implementation:** `~/.config/quickshell`, the author's Quickshell bar. It has the
  widgets and dropdowns Lunebar should match: `bar/` (about 30 widgets), `popups/` (rich dropdowns),
  `services/` (Niri and Hyprland backends, including the Niri EventStream socket). Treat it as
  read-only.

## Decisions so far

- Standalone product in Rust + GTK4 + embedded Lua, not built on Quickshell.
  Licence: MIT. Code from MIT projects (Wayle, Ironbar) may be reused; Ashell is GPL-3.0, so read it
  but don't copy it.
- Bar only. Not in scope: lock screen, idle, notification daemon, polkit agent, launcher, and a
  visual settings app.
- Config: Lua is the only config language. `~/.config/lunebar/init.lua` is the entry point and may
  `require` other files. Styling is GTK CSS with `@define-color` palettes (matugen-friendly). Hot
  reload covers every loaded file.
- Companion programs cover the rest of the Quickshell config: hyprlock, hypridle, hyprpolkitagent,
  swaync, cliphist + fuzzel, swayosd. swayosd is bound to media keys in the compositor; the bar never
  calls it and sets volume/brightness directly. Lunebar ships a swaync-backed bell widget and example
  screenshot/power menus in Lua.
- Layout lives in the config; looks live in CSS (GTK CSS can't arrange widgets).
- Compositors, in order: Hyprland (has every protocol), then Niri, then Sway (a Should, via i3 IPC).
  Headless Sway with the generic backend is the CI compositor from phase 1, including `grim`
  screenshot tests for CSS. It is the only one: Hyprland and Niri backends are tested locally
  (spike #7: on a runner they need vkms + seatd, or nesting in Sway, plus hand-fetched packages).
- Dropdowns are GtkPopovers (xdg_popup with a grab) on every compositor, Niri included; no
  layer-shell overlays and no hyprland-focus-grab. Verified in spike #5 on Hyprland 0.57.2, Niri
  26.04 and Sway 1.12; `spikes/popover-grab` reruns it.
- The bar's layer surface uses keyboard interactivity `none` everywhere, and dropdowns are
  click-only: no text entries for now. Text entries (Wi-Fi password, filters) are #70; with `none`,
  Niri and Sway don't send keys to a popover, and #70 has what the spike found per compositor.
- Dropdown API (#11, `docs/design/dropdowns.md`): `dropdown = function(dd) ... end` on any widget
  (options via `w.dropdown { content, align, arrow, class, max_height }`); the content is built on
  each open under an owner disposed on close. Built-in widgets have default dropdowns (`false`
  removes them), exported as `bar.dropdowns.*` for reuse; no string names. One open at a time; the
  anchor gets `.open`; content taller than the output scrolls. Sub-views are `w.stack`/`w.revealer`
  with a signal, no navigation API. Hover-switching between dropdowns and keyboard navigation are
  not in v1 (the latter waits for #70). IPC and `bar.dropdown.open/close/toggle(name)` use the
  widget's `name` (#75).
- Services object model (#12, `docs/design/services.md`): properties are read-only signals,
  actions are methods; levels are 0–100, times in seconds, unknown is `nil`; services return data,
  not icons or colours. Collections are lists of read-only item tables with a stable `id` and
  methods that act by id. Setters return at once and coalesce; operations whose outcome matters
  (connect, pair, suspend) are async and raise. A service starts on first read and keeps running;
  costly data (Wi-Fi scans, media position, fast DDC/CI, per-core stats) is fetched only while
  subscribed. Every service has an `available` signal; while false, lists are empty and scalars
  `nil`. Options go under `services` in the config table. Custom services are plain Lua modules
  of the same shape (no registry), with `bar.source { init, start }` for data fetched only while
  subscribed. Aim: most flexibility for custom services. They export plain data only; the Lua I/O
  layer matches what Rust services use (`bar.ws`, full `bar.dbus`, `bar.http` with conditional
  requests, `bar.all`/`bar.race`); built-in widgets take a `source` to swap in a Lua service.
  Built-in services stay Rust (reloads, libpulse/bluer/Wayland, isolation). Declarative sources
  (Rust-run specs with `jq`) set aside. Later, if needed: a services VM on its own tokio thread.
  Measured Lua costs are in `docs/research/notes.md` (`spikes/lua-costs`).
- Window thumbnails are deferred past v1; the `window_capture` capability stays so they can be added
  later.
- R11: every backend reports capabilities. Widgets check capabilities, never compositor names, and
  degrade gracefully. Lua sees them as `bar.caps`.
- Built-in widgets are written against the same Lua-facing API as custom ones.
- Reactivity is fine-grained signals (Solid-style): the widget tree is built once, any property may be
  a function that re-runs when the signals it reads change; `w.each` (keyed lists), `w.show` and
  `w.match` handle dynamic structure. No virtual tree or diffing. Details (#10) are in
  `docs/design/lua-api.md`, "Reactivity": `bar.effect` exists and may be async (a newer run cancels a suspended one);
  sets flush once before the next frame; equality is Lua `==` (no deep compare); tables are replaced,
  not mutated; an owner tree disposes subscriptions.
- Widget primitives (#9): each maps to one GTK widget; the catalogue, common props and v1/later split
  are in `docs/design/widgets.md`. Events (`on_click`, `on_scroll`, ...) work on any
  primitive; `w.list` is dropped in favour of `w.each`; `w.entry` waits for #70; inputs are
  controlled by their signal; animation is CSS plus `w.revealer`/`w.stack`.
- Widget syntax is plain Lua tables and functions, no preprocessor; signals have `:map(fn)` for
  derived values. Fennel/JSX-style syntax rejected.
- Lua 5.4 via mlua. The VM lives on the GTK main thread; services run on tokio and send updates over
  channels. Every Lua callback runs as a coroutine, and async calls (`bar.http.get`, D-Bus) suspend it
  instead of blocking. Async calls outside a coroutine (e.g. at config load) raise an error.
  Spike #8 verified it (`spikes/lua-async`): each callback is its own Lua thread with its own
  instruction-count hook (mlua hooks are per thread), and a guard gives clear errors for async
  calls at config load or inside the user's `coroutine.wrap`.
- Keeping the main loop responsive (`docs/design/architecture.md`): in callbacks the blocking
  standard-library calls (`io.open`/reads, `io.popen`, `os.execute`) run on tokio and suspend;
  nothing in `bar.*` waits synchronously; no stdin, `print` goes to the logger, no C modules;
  incremental GC stepped in idle time; callbacks over 8 ms logged; a watchdog names stalls; service
  updates capped at ~4 ms per frame. The reactive runtime goes through an executor trait, not GLib
  directly.
- Hot reload builds the new config in a fresh VM (and CSS in a new provider) and swaps only on success;
  failures keep the old bar and show a `.lunebar-error` widget. A broken config at startup falls back
  to a built-in default. Services survive reloads; Lua state does not (`bar.persist` is deferred).
- v1 also includes: app_id-to-icon lookup with Lua overrides, matching outputs by model/description
  with hotplug, a `hide_on_fullscreen` option, and generated LuaLS annotations with `lunebar init` /
  `lunebar check`.
- Dependencies: focused crates (`system-tray`, `libpulse-binding`, `bluer`, `niri-ipc`,
  `swayipc-async`, `oo7`, ...), own thin zbus proxies for NetworkManager/UPower/MPRIS, own Hyprland IPC
  client. Don't depend on wayle-services; copy pieces (MIT) with attribution. The full table is in
  `docs/design/architecture.md`.

## Workflow

- Never push to `main`. Work on a branch, push it, and open a PR with `gh pr create`. A pre-push hook
  enforces this locally (GitHub can't, while the repo is private on the Free plan).
- CI (`.github/workflows/ci.yml`) runs on `ubuntu-26.04` runners (24.04 lacks gtk4-layer-shell), not
  containers: cargo fmt/clippy/test, cargo deny, the pre-commit hooks, and a headless Sway smoke job.
  PRs run all of it; pushes to `main` only build and test (and save the build cache); a weekly
  schedule runs cargo deny.
  `CI ok` is the one check to require once branch protection is possible.
- Hooks: `pre-commit install` once per clone. Toolchain is pinned in `rust-toolchain.toml` (rustup);
  Lua is linted by `lua-language-server --check` with `.luarc.json`, formatted by StyLua.

## Tools

- `tools/bench/run.sh <cmd>` starts a headless Sway session and runs `<cmd>` inside it.
  `tools/bench/measure.sh <label> <settle_s> <sample_s> -- <bar cmd>` prints PSS, RSS and CPU.
  Example: `tools/bench/run.sh tools/bench/measure.sh waybar 15 30 -- waybar`
- `tools/bench/qsmin/shell.qml` is the one-clock Quickshell baseline (64 MB PSS in `notes.md`):
  `tools/bench/run.sh tools/bench/measure.sh qsmin 15 30 -- qs -p tools/bench/qsmin`
- `tools/protoscan.sh <dir-of-cloned-repos>` greps cloned bar repos for the Wayland protocols they
  bind.
