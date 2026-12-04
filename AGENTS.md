# Lunebar

A Wayland status bar: Vala + GTK4 with embedded GJS. Built-in widgets, custom widgets, dropdowns
and data sources are JavaScript run in-process; styling is GTK CSS. MIT. Bar only (no lock screen,
launcher, notification daemon, ...).

## Read first

- **Design docs are the source of truth:** `docs/design/`, one file per topic, indexed in
  `docs/design/README.md`. Read the relevant ones before planning; when a decision changes, update
  them (and this file, if a rule below changes) in the same PR. Follow-ups and spike results live
  in GitHub issues. Never update the old Claude Docs copy.
- Where to look: JS runtime, source layout, threads, dependencies → `architecture.md`; JS API,
  reactivity, generators → `api.md`; config schema → `config.md`; widget primitives →
  `widgets.md`; built-in widgets → `builtins.md`; services and feeds → `services.md`; dropdowns →
  `dropdowns.md`; CSS and themes → `theming.md`; capabilities → `capabilities.md`; errors and
  logging → `diagnostics.md`; CLI and socket → `ipc.md`; icons → `icons.md`; why Vala/GJS →
  `language.md`.
- Research: `docs/research/` (bar comparison, measurements, per-compositor protocols).
- Reference implementation: `~/.config/quickshell` (the author's Quickshell bar). Read-only.

## Rules that cut across the code

- JS API shape: `name(content, options)`; content is only what has no default, options last.
  Common case is one short call; plain values in and out (never GObjects/GVariants); everything is
  cleaned up through its owner. Names are `snake_case`.
- Vala reads JS-provided objects through properties and `notify`, never interface getters; Lunebar
  interfaces never return `double` (GJS garbles float returns from JS vfuncs).
- Threads: JS and JS-visible objects on the main thread only; blocking work goes to
  `Lunebar.Pool.run()`. The main thread never waits on a worker, workers never wait on each other,
  no synchronous D-Bus, no nested main loops, everything that waits has a timeout.
- Code that waits more than once is a generator yielding Promises (`async` loses the owner after
  the first `await`).
- Widgets check `bar.caps`, never compositor names.
- Logging: Vala uses `Lunebar.Log` bound loggers (`log.warn`, `log.failed`), never GLib's
  `warning ()`; JS uses `console`.
- `public` Vala is the JS API; everything else `internal` (or `[GIR (visible = false)]`).
- Licences: MIT code may be reused with attribution; LGPL libraries may be linked; GPL code
  (Ashell) is read only.

## Code structure

- One purpose per class and function; a one-line comment when the name doesn't say it. A function
  with several steps is a short list of calls named after the steps.
- Small: functions about 25 lines at most; one main type per file. Split before growing.
- Names say what: verbs for functions, nouns for types, booleans as facts. No `Manager`, `Helper`,
  `Utils`, `do_`/`handle_`, or non-domain abbreviations.
- Testable: logic is given its globals (display, clock, singletons) or an interface for them; only
  the outer layer (`Application`) wires real ones. Every seam's fake goes in `tests/support/`.
- Pure decisions; side effects at the edges behind a seam.
- Every change comes with tests; a bug fix starts with a failing test.
- No reference cycles: long-lived signal handlers are methods, deferred callbacks hold a `WeakRef`;
  tests check freeing with a `WeakRef`.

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
