# Lunebar

A Wayland status bar: Rust + GTK4 (gtk4-rs) with embedded QuickJS-ng (`rquickjs`). Built-in
widgets, custom widgets, dropdowns and data sources are JavaScript run in-process; styling is GTK
CSS. MIT. Bar only (no lock screen, launcher, notification daemon, ...).

**Porting in progress (#134).** The design docs and the rules below describe the Rust target. Until
the port lands, the Vala + GJS tree in `src/` still builds with meson as in "Workflow"; don't
extend it beyond what the port needs.

## Read first

- **Design docs are the source of truth:** `docs/design/`, one file per topic, indexed in
  `docs/design/README.md`. Read the relevant ones before planning; when a decision changes, update
  them (and this file, if a rule below changes) in the same PR. Follow-ups and spike results live
  in GitHub issues. Never update the old Claude Docs copy.
- Where to look: JS runtime, source layout, threads, dependencies → `architecture.md`; JS API,
  reactivity, generators → `api.md`; config schema → `config.md`; widget primitives →
  `widgets.md`; built-in widgets → `builtins.md`; services and feeds → `services.md`; dropdowns →
  `dropdowns.md`; CSS and themes → `theming.md`; capabilities → `capabilities.md`; errors and
  logging → `diagnostics.md`; CLI and socket → `ipc.md`; icons → `icons.md`; why Rust/QuickJS-ng,
  the swappable engine → `language.md`.
- Research: `docs/research/` (bar comparison, measurements, per-compositor protocols).
- Reference implementation: `~/.config/quickshell` (the author's Quickshell bar). Read-only.

## Rules that cut across the code

- JS API shape: `name(content, options)`; content is only what has no default, options last.
  Common case is one short call; plain values in and out (never handles or wire types); everything
  is cleaned up through its owner. Names are `snake_case`.
- Engine boundary: only `src/engine/` imports `rquickjs`. Host functions take and return plain
  values; the bridge holds no engine value but `dispatch`; widgets, handlers and timers are `u32`
  handles; GTK closures capture ids and a `Weak`, never JS values. The JS layer uses standard
  ES2023 plus the host object.
- Bridge: re-entrant deliveries are queued and flushed by the host-call wrapper; promise jobs are
  drained at the end of every entry into JS; shutdown frees every handle, then `dispatch`, then
  the runtime. Every handle a host function creates has a free the owner calls.
- Threads: JS and JS-visible objects on the main thread only (they are `!Send`); blocking work goes
  to `Pool::run()`. The main thread never waits on a worker, workers never wait on each other,
  no synchronous D-Bus, no nested main loops, no second async executor, everything that waits has
  a timeout.
- Code that waits more than once is a generator yielding Promises (`async` loses the owner after
  the first `await`).
- Widgets check `bar.caps`, never compositor names.
- Logging: Rust uses bound loggers from `src/log/` (`warn!(log, ...)`, `failed!(log, err, ...)`),
  never `eprintln!` or GLib's `g_warning!`; JS uses `console`.
- The JS API is the host functions plus `js/lunebar/`; adding a host function is an API decision.
  Rust items are private or `pub(crate)` unless a test or `main.rs` needs them.
- No `unsafe` outside `src/engine/` and FFI glue (`src/wayland/`), each block with a `SAFETY:`
  comment; no `unwrap()`/`expect()` on values from outside the program (config, daemons, files).
- Licences: MIT code may be reused with attribution; LGPL libraries may be linked; GPL code
  (Ashell) is read only.

## Code structure

- One purpose per class and function; a one-line comment when the name doesn't say it. A function
  with several steps is a short list of calls named after the steps.
- Small: functions about 25 lines at most; one main type per file. Split before growing.
- Names say what: verbs for functions, nouns for types, booleans as facts. No `Manager`, `Helper`,
  `Utils`, `do_`/`handle_`, or non-domain abbreviations.
- Testable: logic is given its globals (display, clock, singletons) or a trait for them; only
  the outer layer (`Application`) wires real ones. Every seam's fake goes in `src/testing/`
  (`tests/support/` for the Vala tree until the port lands).
- Pure decisions; side effects at the edges behind a seam.
- Every change comes with tests; a bug fix starts with a failing test.
- No reference cycles: GTK closures and deferred callbacks hold a `Weak`/`glib::WeakRef`, never an
  `Rc` of their owner; tests check freeing with a weak reference and the bridge's live counts.

## Workflow

- Never push to `main`: branch, push, `gh pr create` (a pre-push hook enforces it).
- Build: `meson setup builddir` once, then `meson compile -C builddir && meson test -C builddir`.
  valac runs with `--fatal-warnings`. Missing `.vapi`s live in `vapi/`.
- Tests:
  - Vala units: `tests/unit/`, `meson test -C builddir --suite unit`.
  - JS: modules in `tests/js/` using `tests/js/harness.js`; one by hand:
    `builddir/src/lunebar --test tests/js/signals.js`. GTK-building JS tests are also suite `gtk`
    and skip without a display: `tools/bench/run.sh meson test -C builddir --suite gtk`.
  - Smoke/perf on headless Sway: `tools/bench/run.sh tests/smoke/bars.sh builddir`,
    `tests/perf/{churn,budget,valgrind}.sh`.
- Local CI: run `tools/ci/local.sh [build unit sanitizers smoke perf valgrind]` before pushing
  anything touching the build, tests or CI (podman, Ubuntu 26.04 like the runner). Apt packages go
  in `tools/ci/apt-*.txt`, never inline in the workflow.
- Hooks (`pre-commit install`): vala-lint, `meson format` (fix:
  `meson format -c meson.format -i -r .`), Biome, clang-format, shellcheck, typos. No Vala
  formatter. clang-tidy is meson test `clang-tidy` (suite `lint`).
- Headless Sway is the only CI compositor; Hyprland and Niri are tested locally.

## Tools

- `tools/bench/run.sh <cmd>`: run `<cmd>` in a headless Sway session.
- `tools/bench/measure.sh <label> <settle_s> <sample_s> -- <bar cmd>`: PSS, RSS and CPU.
