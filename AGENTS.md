# Lunebar

A Wayland status bar: Rust + GTK4 (gtk4-rs) with embedded QuickJS-ng (`rquickjs`). Built-in
widgets, custom widgets, dropdowns and data sources are JavaScript run in-process; styling is GTK
CSS. MIT. Bar only (no lock screen, launcher, notification daemon, ...).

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
- Reference implementation: `~/.config/quickshell` (the author's Quickshell bar). Read-only, and
  only on the author's machine; elsewhere the design docs stand alone.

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
  the runtime. Every handle a host function creates goes in the bridge's one table, and the owner
  frees it with `free(id)`.
- Threads: JS and JS-visible objects on the main thread only (they are `!Send`); blocking work goes
  to `host::pool::run()`. The main thread never waits on a worker, workers never wait on each other,
  no synchronous D-Bus, no nested main loops, no second async executor, everything that waits has
  a timeout.
- Code that waits more than once is a generator yielding Promises (`async` loses the owner after
  the first `await`).
- Widgets check `bar.caps`, never compositor names.
- Logging: Rust uses the `log` crate's macros, with the service's name as the target
  (`log::warn!(target: "network", ...)`; core code needs none), never `eprintln!` or GLib's
  `g_warning!`; JS uses `console`.
- The JS API is the host functions plus `js/lunebar/`; adding a host function is an API decision.
  Rust items are private or `pub(crate)` unless a test or `main.rs` needs them.
- No `unsafe` outside `src/engine/`, FFI glue (`src/wayland/`) and environment changes at the
  start of `main`, each block with a `SAFETY:` comment (`unsafe_code` is denied crate-wide and
  allowed per function with `#[expect]`); no `unwrap()`/`expect()` on values from outside the
  program (config, daemons, files).
- JS is type-checked from its JSDoc (`tsc`, strict): new JS comes with JSDoc types, and a cast
  needs a reason; prefer a checked narrowing.
- Licences: MIT code may be reused with attribution; LGPL libraries may be linked; GPL code
  (Ashell) is read only.

## Code structure

- One purpose per class and function; a one-line comment when the name doesn't say it. A function
  with several steps is a short list of calls named after the steps.
- Small: functions about 25 lines at most; one main type per file. Split before growing.
- Names say what: verbs for functions, nouns for types, booleans as facts. No `Manager`, `Helper`,
  `Utils`, `do_`/`handle_`, or non-domain abbreviations.
- Testable: logic is given its globals (display, clock, singletons) or a trait for them; only
  the outer layer (`app`) wires real ones. Every seam's fake and shared test helper goes in
  `src/testing/`; tests that touch GLib's main context run through `testing::on_main_context`.
- Pure decisions; side effects at the edges behind a seam.
- Every change comes with tests; a bug fix starts with a failing test.
- No reference cycles: GTK closures and deferred callbacks hold a `Weak`/`glib::WeakRef`, never an
  `Rc` of their owner; tests check freeing with a weak reference and the bridge's live counts.

## Workflow

- Never push to `main`: branch, push, `gh pr create` (a pre-push hook enforces it).
- Build: `cargo build`; lint: `cargo clippy --all-targets -- -D warnings`. The toolchain is
  `rust-toolchain.toml`'s.
- Tests:
  - Rust units: `#[cfg(test)]` modules beside the code, `cargo test --lib`.
  - JS: modules in `tests/js/` using `tests/js/harness.js`, run by `cargo test --test js`; one by
    hand: `target/debug/lunebar --test tests/js/signals.js`. Widget tests skip (77) without a
    display: `tools/bench/run.sh cargo test --test js`.
  - Smoke/perf on headless Sway: `tools/bench/run.sh tests/smoke/bars.sh target/debug`,
    `tests/smoke/styles.sh`, `tests/perf/{churn,budget,valgrind}.sh` (churn and budget on
    `target/release`).
- Local CI: run `tools/ci/local.sh [build test sanitizers smoke perf valgrind]` before pushing
  anything touching the build, tests or CI (podman, Ubuntu 26.04 like the runner). Apt packages go
  in `tools/ci/apt-*.txt`, never inline in the workflow.
- Hooks (`pre-commit install`): rustfmt (fix: `cargo fmt`), tsc (JSDoc types), Biome, shellcheck,
  typos.
- Headless Sway is the only CI compositor; Hyprland and Niri are tested locally.

## Tools

- `tools/bench/run.sh <cmd>`: run `<cmd>` in a headless Sway session.
- `tools/bench/measure.sh <label> <settle_s> <sample_s> -- <bar cmd>`: PSS, RSS and CPU.
