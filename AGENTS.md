# Lunebar

A Wayland status bar: Vala + GTK4 with an embedded JavaScript runtime (GJS), styled with GTK CSS.
Standard widgets are built in; custom widgets, dropdowns and data sources are written in JavaScript
and run in-process.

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

- Standalone product in Vala + GTK4, configured in JavaScript run by embedded GJS; not built on
  Quickshell. Why: the audience is the author (fluent in JS), Vala is GTK's own language with
  GNOME's libraries, and introspection gives JS bindings for free.
  Measurements, alternatives and spikes are in `docs/design/language.md`. Licence: MIT. MIT code
  may be reused with attribution; LGPL libraries (Astal, GNOME's) may be linked; GPL code (Ashell)
  is read only.
- One executable: built-in JS, default CSS, the default config and the API typelib are embedded as
  GResources; GJS imports built-ins from `resource:///` (spike in `spikes/gjs/embed`).
- JS runtime (#89, `docs/design/architecture.md`, "The JS runtime"): JS drives, Vala reacts.
  `Engine` (Vala only) owns the one `GjsContext`, registers `lunebar` with
  `gjs_context_register_module` and runs `js/lunebar/boot.js`, then returns; boot imports
  `init.js` (or the default), awaits and validates its export, and acts through
  `Lunebar.Runtime`, the passive public object JS holds (`config_dir`, `config_uri`, files to
  watch; apart from `Engine`, or the two would keep each other alive). Loaded files come from
  chaining SpiderMonkey's module resolve hook (`src/runtime/module_hook.cpp`, the only C++, a
  static library of its own so valac never sees mozjs); `Runtime` also tracks what never resolves
  (missing `try_import` paths, files that fail to compile).
- The 'lunebar' module has named exports, no default (#89 revised #13): `import { w, svc, state }
  from 'lunebar'`, or `import * as bar from 'lunebar'`; docs write `bar.x` for export `x`.
- Reload is a process restart when config or CSS changes (CSS can reload in place). A fresh
  `GjsContext` can't load GTK twice, and re-importing modules leaks untracked callbacks.
- GJS bug: floating-point returns from JS-implemented vfuncs reach C as garbage. Rule: Vala reads
  JS-provided objects through properties and `notify`, never interface getters; Lunebar interfaces
  never return `double`.
- Bar only. Not in scope: lock screen, idle, notification daemon, polkit agent, launcher, and a
  visual settings app.
- Config: JavaScript is the only config language. `~/.config/lunebar/init.js` (an ES module) is the
  entry point and may `import` other files. Styling is GTK CSS with the palette as CSS custom
  properties (matugen-friendly). Any loaded file changing restarts the bar.
- Theming (#15, `docs/design/theming.md`): minimum GTK 4.20. GTK's built-in theme is pinned
  (`GTK_THEME` dropped from the bar's environment, kept for children). Providers above `gtk.css`,
  lowest first: the base stylesheet (structure and states, `USER + 1`; `base_style: false` drops
  it), the built-in default theme's palette (`USER + 2`, under every theme), the theme
  (`USER + 3`), the config folder's `style.css` (`USER + 4`, loaded when it exists, unnamed) and
  `bar.css` (`USER + 5`). The config's `theme` key (default `'default'`, or a signal that swaps it in
  place) names `themes/<name>/theme.css` in the config folder, else a built-in theme; a theme sets
  only what it changes and pulls in its other files with `@import`. No `style` list. The
  palette is custom properties on `:root` (`--surface`, `--accent`, `--warning`, `--danger`, ...),
  not `@define-color`: they cascade, so a palette can be scoped to a bar or switched by a class.
  Lunebar sets each CSS provider's colour scheme from the portal, so `prefers-color-scheme` works.
  Lunebar's classes are snake_case (`.mic_muted`); values from outside keep their spelling
  (`.power-saver`). Children of sections and groups get `.module`; interactive widgets
  `.clickable`. No blur behind dropdowns yet (they are xdg_popups). Theme switching restarts
  nothing: themes swap from a signal, presets within one are classes on the bar from a signal;
  continuous values go through `bar.css(() => text)` (re-applied when its signals change). Runtime picks
  survive restarts through `bar.persist(key, init)` (v1; JSON in `$XDG_STATE_HOME/lunebar/`,
  writes coalesced).
- Friendly custom code: users never touch libsoup, GIO, JSON parsers or GObject. Vala utility
  classes (`Lunebar.Http`, `WebSocket`, `DBus`, `Process`, `Watch`, ...) wrap the libraries; a thin
  JS layer embedded in the binary turns them into the `bar.*` API (`bar.http`, `bar.ws`, `bar.poll`,
  `bar.state`, `bar.service`). Custom services are plain JS objects of reactive signals, and Vala
  services are wrapped into the same shape, so built-in JS widgets read both alike.
- One argument shape for every JS call (api.md, "Principle"): `name(content, options)`. Content is
  only what has no sensible default (`bar.poll(every, fn)`, `bar.ws(url)`, `w.label(text)`);
  everything with a default goes in an optional options object last; content never goes inside the
  options.
- As little boilerplate as possible (`docs/design/api.md`, "Principle"): every JS API, now and
  later (`poll`, `http`, `exec`, `service`, ...), makes the common case one short call with
  defaults, takes and returns plain values (strings, objects, Promises, signals; never GObjects or
  GVariants), cleans up through its owner, and is designed example first: prefer shorter user code
  over a smaller API.
- Companion programs cover the rest of the Quickshell config: hyprlock, hypridle, hyprpolkitagent,
  swaync, cliphist + fuzzel, swayosd. swayosd is bound to media keys in the compositor; the bar never
  calls it and sets volume/brightness directly. Lunebar ships a swaync-backed bell widget and example
  screenshot/power menus in JS.
- Layout lives in the config; looks live in CSS (GTK CSS can't arrange widgets).
- Compositors, in order: Hyprland (has every protocol), then Niri, then Sway (a Should, via i3 IPC).
  Headless Sway with the generic backend is the CI compositor from phase 1, including `grim`
  screenshot tests for CSS. It is the only one: Hyprland and Niri backends are tested locally
  (spike #7: on a runner they need vkms + seatd, or nesting in Sway, plus hand-fetched packages).
- Dropdowns are GtkPopovers (xdg_popup with a grab) on every compositor, Niri included; no
  layer-shell overlays and no hyprland-focus-grab. Verified in spike #5 on Hyprland 0.57.2, Niri
  26.04 and Sway 1.12 (results in issue #5).
- The bar's layer surface uses keyboard interactivity `none` everywhere, and dropdowns are
  click-only: no text entries for now. Text entries (Wi-Fi password, filters) are #70; with `none`,
  Niri and Sway don't send keys to a popover, and #70 has what the spike found per compositor.
- Dropdown API (#11, `docs/design/dropdowns.md`): `dropdown: dd => ...` on any widget
  (options via `w.dropdown(content, { align, arrow, class, max_height })`); the content is built on
  each open under an owner disposed on close. Built-in widgets have default dropdowns (`false`
  removes them), exported as `bar.dropdowns.*` for reuse; no string names. One open at a time; the
  anchor gets `.open`; content taller than the output scrolls. Sub-views are `w.stack`/`w.revealer`
  with a signal, no navigation API. Hover-switching between dropdowns and keyboard navigation are
  not in v1 (the latter waits for #70). IPC and `bar.dropdown.open/close/toggle(name)` use the
  widget's `name` (#75).
- Services object model (#12, `docs/design/services.md`): built-in services are Vala GObjects.
  State is properties that notify individually; setters are writable properties (the property
  follows the daemon's confirmation; writes coalesce); commands return at once; operations whose
  outcome matters are Vala `async` (Promises in JS, rejected with an `Error`). Levels are 0–100,
  times in seconds; unknown is `null`, or `NaN` for numbers. Collections are `Gio.ListModel`s of
  live item objects with a construct-only `id`. No methods named `connect`/`disconnect`. Work follows
  demand (#102): each service splits its work into feeds, each field belongs to one, and a feed
  runs while any of its fields is read by a built widget, open dropdown or effect (built, not
  visible), stopping 10 s (`linger`) after the last reader; stopped feeds keep their last values.
  Readers never hold data; `hold()` is only for intents (Bluetooth discovery, fast DDC/CI). Always
  on: compositor, tray host, stay awake, media's player tracking. Events only for what leaves no
  state (`svc.media.on('seeked', fn)`); handlers are owned and count as subscribers.
  `lunebar msg services` lists feeds, running or not, and their subscribers. Every service has
  `available`.
  Options go under `services` in the config. Built-in widgets take a `source` to swap in another
  service. Sources are code, never Vala-run specs; but I/O calls (`http`, `exec`, `watch.file`,
  `bus.objects`) take an optional `pick`, a jq program (libjq) run on the thread pool, so a large
  payload reaches JS already reduced (#117, api.md "Reducing large results").
- Window thumbnails are deferred past v1; the `window_capture` capability stays so they can be added
  later.
- R11: every backend reports capabilities. Widgets check capabilities, never compositor names, and
  degrade gracefully. Config code sees them as `bar.caps`. The set (#14, `docs/design/capabilities.md`):
  `workspaces`, `windows`, `move_windows`, `urgent`, `fullscreen`, `columns`, `keyboard_layout`,
  `modes`, `overview`, `power_off_monitors`, `quit`, `blur`, `popup_keys`, `window_capture`. Static
  (probed before the config runs), booleans named after the feature; unknown names throw. Missing
  single fields are `null`/`NaN`, not capabilities. Built-in widgets declare `needs` and build
  nothing without them. Bar option `blur` uses ext-background-effect and sets `.blur`.
  `LUNEBAR_BACKEND=generic` and `LUNEBAR_CAPS=-name` test the fallbacks.
- Built-in widgets are JS, written against the same API as custom ones and embedded in the binary.
  The v1 set (#16, `docs/design/builtins.md`, one table per widget): `workspaces`,
  `focused_window`, `taskbar`, `urgent`, `keyboard_layout`, `mode`, `tray`, `clock`, `volume`,
  `network`, `bluetooth`, `battery`, `power_profile`, `media`, `system`, `brightness`,
  `stay_awake`, `quick_settings`, `notifications` (swaync via the JS service `svc.swaync`), and
  `errors` (#18). A
  built-in's default `name` is its type; state is classes, thresholds are options; `format`
  options are functions (strftime for the clock). Power and screenshot menus, column dots and the
  overview button are examples; the author's home widgets are dogfood (#53). Right-click dropdowns
  use `w.dropdown(content, { button: 'right' })`; the app menu uses `bar.apps.lookup(app_id)`.
- Reactivity is fine-grained signals (Solid-style): the widget tree is built once, any property may be
  a function that re-runs when the signals it reads change; `w.each` (keyed lists), `w.show` and
  `w.match` handle dynamic structure. No virtual tree or diffing. Details (#10) are in
  `docs/design/api.md`, "Reactivity": `bar.effect` exists and may wait (a newer run
  cancels one still waiting); sets flush once before
  the next frame; equality is `Object.is` (no deep compare); objects are replaced, not mutated; an
  owner tree disposes subscriptions.
- Code that waits more than once is a generator (#90, api.md "Reactivity"): every callback that may
  wait (effects, poll `fn`, service setup and members, handlers, `bar.all`/`race`) may be a
  generator that `yield`s Promises; Lunebar resumes it with the owner set, and cancels it with
  `return()`. `async` functions are accepted too, but own their calls only until the first `await`:
  GJS can't restore an owner across `await` (both attempts failed, results in #90).
- Widget primitives (#9): each maps to one GTK widget; the catalogue, common props and v1/later split
  are in `docs/design/widgets.md`. Events (`on_click`, `on_scroll`, ...) work on any
  primitive; `w.list` is dropped in favour of `w.each`; `w.entry` waits for #70; inputs are
  controlled by their signal; animation is CSS plus `w.revealer`/`w.stack`.
- Widget syntax: plain JS objects and functions, no build step. One form per primitive,
  `w.x(content, options)`: `w.row([a, b], { spacing: 4 })`, `w.label(text, { class })`,
  `w.button([w.icon(i), 'Go'], { on_click })`, `w.each(items, n => w.label(n.title))` (rows and
  `w.show` branches get an item's fields as signals), `w.show(when, child, fallback)`,
  `w.match(value, cases, fallback)`. No alternative forms; `class` is a string or an object of
  conditions. Signals have `.map(fn)` for derived values. Names are `snake_case`, matching the GObject API.
- Config schema and JS API (#13, `docs/design/config.md`, `docs/design/api.md`): `w.*` returns
  blueprints built per mount (each bar, dropdown open, `w.each` row), so one layout serves every
  output; per-mount state goes in component functions `({ output, bar }) => ...`. `bars` is an
  object keyed by bar name; `output` matches connector globs, `{ make, model, description }` (string
  or RegExp) or a function; `w.group` and `collapse` from the reference bar. `bar.merge` merges
  plain objects, replaces arrays, and `null` removes a key; `bar.try_import` for per-host files.
  Unknown keys and options are errors with file:line and a suggestion; `lunebar check` prints them.
  No global widget-defaults table. `bar.poll` runs only while read; `bar.http` rejects non-2xx unless
  `check: false`; streams are callbacks; `bar.exec`/`bar.spawn`/`bar.process`. Vala services are
  wrapped as signals (lists as signals of arrays of live items). `bar.service(name, ({ available,
  feed, family, when_held }) => ...)`: `feed` for work behind several signals, `family` for one
  shared signal per key (a Prometheus query), owned by the service; `when_held` for intents. JS only, no TypeScript in v1; `.d.ts` generated (ts-for-gir plus `tsc`
  declarations), checked in, written by `lunebar init`.
- Icons (`docs/design/icons.md`): a curated set of Pictogrammers MDI (Apache-2.0) and Octicons (MIT)
  filled SVGs embedded as GResources, so built-ins need no icon theme or font. Config code names
  them as `bar.icon.<name>` (meaning-based `snake_case` names, typed; level helpers like
  `bar.icon.battery(pct, { charging })`). Nerd Font glyphs are opt-in (`icons.style: 'glyph'` or
  `{ glyph, fallback }`), checked for font coverage with fallback; never required. Config `icons`
  is `{ style, names, apps }`; `~/.config/lunebar/icons/` overrides any icon. Named icons skip the
  system theme; app icons use it.
- Source layout (#87, `docs/design/architecture.md`, "Source layout and internals"): all Vala in
  namespace `Lunebar`, built as a static `lunebar-core` linked into the one executable with
  `--export-dynamic`; the GIR names no shared library, so GJS finds symbols in the binary. `public`
  is the JS API, everything else `internal`; what `main.vala` or tests need beyond the API is
  `public` with `[GIR (visible = false)]`. Folders: `src/{core,log,runtime,api,services,
  compositor,wayland,ipc}`, top-level `js/{lunebar,widgets,default}`, `data/`, `protocols/`, `vapi/`,
  `tests/{unit,js,smoke}`, `types/`. `svc.compositor` is one public `Compositor` filled by an
  internal `Backend` (`async start()` returns `Caps`, a GObject of booleans); chosen by
  `LUNEBAR_BACKEND`, then Hyprland/Niri/Sway env vars, else generic. Services derive from
  `Lunebar.Service` (feeds, linger, `feed_of`, holds, coalescing `Setter`, an options GObject).
  `Lunebar.Pool.run()` is the one thread pool. No `Component` interface: components (bars
  included) are `Gtk.Widget`s, common props are applied by one JS function, and blueprints are
  built with a `Mount` context (output, bar, owner). Tests: `GLib.Test` units, replayed compositor IPC,
  python-dbusmock, JS tests through a hidden `lunebar --test`, smoke scripts on headless Sway.
- Event loop: everything on GTK's main loop. Vala services talk to daemons with GIO async APIs;
  blocking work goes to a GLib thread pool. JS awaits Vala `async` methods as Promises.
- Keeping the main loop responsive (`docs/design/architecture.md`): Lunebar's API never waits
  synchronously; config code uses async APIs (a convention, not a sandbox); a watchdog names stalls.
- Threads and deadlock (same file): JS runs on the main thread only. Vala uses a GLib thread pool
  for blocking or CPU-heavy work, exposed to JS as Promises. Rules: the main thread never waits on
  a worker; workers never wait on each other; only the main thread touches JS-visible objects
  (signals, properties); no synchronous D-Bus calls; no nested main loops; everything that waits
  has a timeout.
- Errors: a broken config at startup falls back to the built-in default; an edited config is checked
  in a child process before restarting, so a broken edit keeps the running bar, shows the error in
  `w.errors` and sends one desktop notification.
- Diagnostics (#18, `docs/design/diagnostics.md`): programming errors (exceptions, failed checks,
  CSS parse errors, stalls) are shown in `w.errors`, a built-in added to each bar (bar key
  `errors: false` removes it; `bar.errors` exposes the list; deduplicated, at most 50; config and
  CSS entries clear when fixed). Operational failures (`GLib.Error`, HTTP, timeouts) are only
  logged, once per streak. Logs go to stderr, or journald when stderr is the journal, through one
  GLib writer; levels `debug|info|warn|error` per source (`core`, `config`, backend, service
  name); `msg log` > `--log-level` > `log_level`; repeats collapse. No logging API besides
  `console`, which adds `file:line`, the source from the owner and the widget; Vala has one
  internal `Lunebar.Log`: Vala logs through bound loggers (`Log.source (name)` held by services and
  backends, `Log.core`; `log.warn (...)`, `log.failed (e, ...)` at warn), never GLib's `warning ()`;
  JS through `Log.console`; tests check logs with `LogCapture`. Slow callbacks: 16 ms debug, 50 ms warn, 1 s
  stall (watchdog thread waking every 500 ms).
- IPC and CLI (#17, `docs/design/ipc.md`): one executable; `lunebar [--config dir] [--replace]
  [--log-level spec]`, `check`, `init`, `secret set|clear`, and `lunebar msg` with
  `open|close|toggle <dropdown>`, `bar show|hide|toggle [bar]`, `call <name> [args]`, `reload`,
  `outputs`, `services`, `info`, `errors [clear]`, `stats`, `log <level>`, `heap <file>`,
  `quit` (`--output`, `--json`; exit 1 error, 2 usage, 3 no bar). A Unix socket at
  `$XDG_RUNTIME_DIR/lunebar/<wayland display>.sock` (`LUNEBAR_SOCKET` overrides, set for children),
  one JSON request and reply per connection; not D-Bus, whose unique name is per bus and collides
  with nested test compositors. One bar per display through a `flock`. Restarts `execv` the same
  pid, keeping the socket and lock open, so commands sent mid-restart wait in the backlog; manual
  hide survives a restart. `bar.ipc.on(name, fn)`: string args, the return value (awaited, 10 s) is
  the reply, one handler per name, registered at a module's top level. `SIGHUP` reloads. No event
  stream or eval command in v1.
- v1 also includes: app_id-to-icon lookup with config overrides, matching outputs by
  model/description with hotplug, a `hide_on_fullscreen` option, and TypeScript definitions
  generated from the API's introspection data (ts-for-gir) with `lunebar init` / `lunebar check`.
- Dependencies: GNOME libraries and thin GIO D-Bus proxies (NetworkManager, UPower, BlueZ, MPRIS,
  logind, power profiles), libsoup 3, GJS, own SNI host (Astal's Tray as reference), WirePlumber or
  libpulse for audio, own compositor IPC clients, wayland-client for the generic backend. The full
  table is in `docs/design/architecture.md`.

## Code structure

- **One purpose per class and per function**, stated in a one-line comment when the name alone
  doesn't say it. A class that needs "and" to describe it is two classes; a function with several
  steps is a short list of calls to functions named after the steps (`Bars.reconcile`).
- **Small:** functions fit on a screen, about 25 lines at most; files hold one main type and its
  helpers. Split before adding to something long.
- **Names say what, not how:** verbs for functions (`place_matching_specs`,
  `warn_once_if_nothing_matches`), nouns for types (`BarSpec`, `Outputs`). No `Manager`, `Helper`,
  `Utils`, `do_`/`handle_` prefixes, or abbreviations beyond the domain's own (`dbus`, `ipc`).
  Booleans read as facts (`exclusive`, `discarded`).
- **Testable by construction:** logic never reaches for globals (`Gdk.Display.get_default ()`,
  singletons, the clock) itself; it is given them, or an interface standing in for them
  (`BarFactory`, `BarHandle`), and only the thin outer layer (`Application`) wires the real ones.
  Every such interface gets its fake in `tests/support/`.
- **Pure where possible:** decisions (what to place, what matches) in functions of their inputs;
  side effects (windows, sockets, files) at the edges, behind a seam.
- **Every change comes with tests:** unit tests for logic, a headless Sway scenario for what only a
  compositor shows. A bug fix starts with a failing test.
- **No reference cycles:** signal handlers that outlive a call are methods, not closures capturing
  `this`; deferred callbacks hold a `WeakRef`; tests check with a `WeakRef` that objects are freed.

## Workflow

- Never push to `main`. Work on a branch, push it, and open a PR with `gh pr create`. A pre-push hook
  enforces this locally (GitHub can't, while the repo is private on the Free plan).
- CI (`.github/workflows/ci.yml`) runs on `ubuntu-26.04` runners (24.04 lacks gtk4-layer-shell), not
  containers: Meson build and test (valac with `--fatal-warnings`), the unit suite under ASan,
  UBSan and LeakSanitizer, the pre-commit hooks, and a headless Sway job for smoke and perf
  scripts. PRs run all of it; pushes to `main` skip the pre-commit hooks; a nightly
  schedule (and manual dispatch) runs like `main`, with a 300-cycle hotplug leak check. `CI ok` is the one check
  to require once branch protection is possible. Jobs install apt packages through
  `.github/actions/apt-install`, which caches the downloaded `.deb`s (per package list, refreshed
  monthly); pre-commit's environments are cached by config hash.
- Tests: Vala unit tests in `tests/unit/` (`meson test -C builddir --suite unit`); fakes and helpers
  in `tests/support/`. Put every new seam's fake there, never in one test. JS tests are modules in
  `tests/js/` using `tests/js/harness.js`, run by `lunebar --test <file>` (`--suite js`; one by
  hand: `builddir/src/lunebar --test tests/js/signals.js`). JS tests that build GTK widgets are
  also in suite `gtk` and skip (exit 77) without a display; run them with
  `tools/bench/run.sh meson test -C builddir --suite gtk`. Smoke and perf scripts
  take the build dir: `tools/bench/run.sh tests/smoke/bars.sh builddir`, `tests/perf/churn.sh`
  (leaks under hotplug), `tests/perf/budget.sh` (startup, idle memory and CPU tripwires),
  `tests/perf/valgrind.sh` (the bar under memcheck, quit by SIGTERM; fails on any leak or memory
  error; library suppressions with reasons in `tests/perf/valgrind.supp`; nightly, or
  `tools/ci/local.sh build valgrind`).
- Local CI: run `tools/ci/local.sh` before pushing anything that touches the build, tests or CI.
  It runs CI's jobs (`build unit sanitizers smoke perf`, or a subset as arguments) on the working
  tree in a podman container like the runner (`tools/ci/Containerfile`: Ubuntu 26.04, CI's
  packages, no GPU, no session services), so runner-only failures show up locally; `--ref <rev>`
  tests a commit instead. Package lists live in `tools/ci/apt-*.txt`, read by both CI and the
  container: add a dependency there, never inline in the workflow.
- Build: `meson setup builddir` once, then `meson compile -C builddir && meson test -C builddir`.
  Bindings for libraries without a `.vapi` (libgjs) live in `vapi/`.
- Hooks: `pre-commit install` once per clone. They run vala-lint (`vala-lint.conf`; a container
  pinned by digest, so docker or podman is needed), `meson format` (`meson.format`; fix with
  `meson format -c meson.format -i -r .`), Biome (JS and JSON; settings in `biome.json`, which
  excludes `spikes/` and `docs/`), clang-format (C and C++; `.clang-format`), shellcheck
  (`.shellcheckrc`), typos and the usual text checks, and refuse pushes to `main`. There is no Vala
  formatter: uncrustify, which vala-language-server uses, mangles lambdas.
- C++ lint: clang-tidy (`.clang-tidy`) is the meson test `clang-tidy` (suite `lint`), defined when
  clang-tidy is installed (CI installs it), since it needs the compile database. `.clangd` points
  editors at `builddir/compile_commands.json`.

## Tools

- `tools/bench/run.sh <cmd>` starts a headless Sway session and runs `<cmd>` inside it.
  `tools/bench/measure.sh <label> <settle_s> <sample_s> -- <bar cmd>` prints PSS, RSS and CPU.
  Example: `tools/bench/run.sh tools/bench/measure.sh waybar 15 30 -- waybar`
- `tools/bench/gtkmin/gtkmin.vala` is the one-clock GTK4 baseline (25 MB PSS in `notes.md`); the
  build command is in its header.
- `tools/bench/qsmin/shell.qml` is the one-clock Quickshell baseline (64 MB PSS in `notes.md`):
  `tools/bench/run.sh tools/bench/measure.sh qsmin 15 30 -- qs -p tools/bench/qsmin`
- `tools/protoscan.sh <dir-of-cloned-repos>` greps cloned bar repos for the Wayland protocols they
  bind.
