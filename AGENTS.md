# Lunebar

A Wayland status bar: Rust + GTK4 (gtk4-rs) with embedded QuickJS-ng (`rquickjs`). Widgets,
dropdowns and data sources are JavaScript run in-process; styling is GTK CSS. Bar only.

## Read first

- `docs/design/` is the source of truth; `docs/design/README.md` indexes it. Each doc opens with a
  Decisions list; for more, list headings with `rg -n '^#' docs/design/<file>.md` and read only
  that section.
- `docs/` is the public docs site (plain HTML + `style.css` + `site.js`, GitHub Pages). It
  documents only what is implemented — check the code, never the design doc; anything planned is a
  TODO line, not a section. Pages are a lead paragraph then `h2`/`h3` sections; the sidebar's
  navigation tree is generated from those headings by `tools/docs/toc.py` (run it after touching
  headings).
- When a decision changes, update the design doc (and this file, if a rule changes) in the same
  PR. Follow-ups live in GitHub issues.
- Docs are written in American English.
- Doc examples and their screenshots (dummy data only; check each picture) and the generated API
  reference: `docs/development.html#docs-tooling`. Never edit `docs/reference.html` by hand.

## Rules that cut across the code

- JS API: `name(content, options)`, options last; plain values in and out, never handles; names
  `snake_case`; everything cleaned up through its owner. The API is the host functions plus
  `js/lunebar/`; adding a host function is an API decision, declared in `contract/host.json`
  (generating `js/lunebar/generated/host_functions.d.ts` and Rust bindings).
- Only `hosts/rust/src/engine/` imports `rquickjs`. The bridge holds no engine value but `dispatch`; widgets,
  handlers and timers are `u32` handles in the bridge's one table, freed by their owner with
  `free(id)`. GTK closures capture ids and a `Weak`, never JS values or an `Rc` of their owner.
- Threads: JS and JS-visible objects on the main thread only; blocking work goes to
  `io::pool::run()`. No waiting on workers, no synchronous D-Bus, no nested main loops, no second
  async executor; everything that waits has a timeout.
- Code that waits more than once is a generator yielding Promises (`async` loses the owner after
  the first `await`).
- Widgets check `bar.caps`, never compositor names.
- Logging: Rust uses `log` macros with the service name as target (`log::warn!(target: "network",
  ...)`), never `eprintln!`/`g_warning!`; JS uses `console`.
- Rust items are private or `pub(crate)` unless a test or `main.rs` needs them. `unsafe` only in
  `hosts/rust/src/engine/`, `hosts/rust/src/platform/wayland/` and env setup at the start of `main`, each with `SAFETY:`. No
  `unwrap()`/`expect()` on values from outside the program.
- JS is type-checked from JSDoc (`tsc`, strict): new JS has JSDoc types; a cast needs a reason.

## Code structure

- Functions about 25 lines at most; one main type per file. A multi-step function is a list of
  calls named after the steps.
- No `Manager`, `Helper`, `Utils`, `do_`/`handle_`, or non-domain abbreviations.
- Logic is given its globals (display, clock, singletons) or a trait; only `app` wires real ones.
  Fakes that `lunebar --test` also uses (a private D-Bus, a local HTTP server) go in
  `hosts/rust/src/fakes/`; shared test helpers and shared fakes in `hosts/rust/src/testing/`; tests touching GLib's main
  context run through `testing::on_main_context`.
- Every change comes with tests; a bug fix starts with a failing test. Tests check freeing with a
  weak reference and the bridge's live counts.

## Workflow

- Never push to `main`: branch, push, `gh pr create`.
- Check: `cargo clippy --all-targets --message-format=short -- -D warnings`.
- Rust units: `cargo test --lib -q [filter]`.
- JS tests (`tests/js/`, using `harness.js`): one with `target/debug/lunebar --test tests/js/<group>/<name>.js`,
  all with `tests/js/run.py target/debug/lunebar` (or `cargo test --test js`). Widget tests skip (77) without a display.
- Anything needing a display (widget tests, `cargo test --lib`, `cargo test --test styles`, `tests/smoke/`,
  `tests/perf/`) runs in headless Sway: `tools/bench/run.sh <cmd>`; bare, the test entry points
  refuse a live display (`hosts/rust/src/cli/headless.rs`).
- Run `tools/ci/local.sh` before pushing changes to the build, tests or CI; apt packages go in
  `tools/ci/apt-*.txt`.
- Pre-commit hooks: rustfmt (`cargo fmt`), tsc, Biome, shellcheck, typos, gitleaks.
