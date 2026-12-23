# Lunebar C++ host

The C++23 host in `hosts/cpp/`: GTK4 (gtkmm) with embedded quickjs-ng. It replaces the Rust host in
`hosts/rust/` at cutover; until then the Rust host is the reference and the root `AGENTS.md` rules
for the JS API, the contract and the docs still apply. `contract/host.json` and `js/lunebar/` are
shared and unchanged.

## Layers

`core` -> `contract` -> `platform` / `ui` / `engine` / `pick` -> `fakes` -> `services` -> `bridge`
-> `app` -> `main`. A library includes only its own headers and those of libraries below it;
`tools/layer_check.py` enforces it with an allowlist of system headers per layer (a new system
header is a deliberate edit in `meson.build`). Build functionality in the lowest layer that can
hold it, and look for code that can move down.

- `core` is standard C++ only and generic: no library, no host-JS protocol types (those are
  `contract`).
- GTK, gtkmm, GLib and D-Bus only in `platform`, `ui` and above; quickjs-ng only in `engine`.
- Services stay native, as in the Rust host; only `app` and `main` wire real globals.

## Rules

- Prefer standard C++23 and our chosen libraries over custom wrappers: `std::stop_token`,
  `std::chrono`, `std::format`, `std::expected`, `std::move_only_function`, `std::span`.
- Exceptions stay in C++: throw `core::Error` for failures, `std::optional` for non-error misses,
  and wrap every raw C callback in a `noexcept` trampoline. External values are checked, never
  asserted; `LUNEBAR_PRE`/`ASSERT` check only internal invariants. Check a D-Bus reply's type
  before reading it.
- Own resources with `std::unique_ptr`; disconnect signals with `sigc::scoped_connection`. Never
  capture `[&]` or `[=]` in an async or worker-pool lambda, and a coroutine lambda captures nothing:
  its state goes in parameters.
- Every wait is a `Task` in a `TaskScope`, started through `TaskScope::spawn`, with a timeout and a
  `std::stop_token`. A `Task` is never discarded or detached, and a child never destroys its own
  scope.
- Code structure follows the root `AGENTS.md`: functions about 25 lines, one main type per file, no
  `Manager`/`Helper`/`Utils`/`do_`/`handle_` names, logic is given its globals or an interface.
- Every change comes with tests; a bug fix starts with a failing test. Tests check freeing (a
  `weak_ptr` expires) and the bridge's live handle counts.
- Never script edits with sed or python. Comment only a non-obvious why.

## Build and test

```sh
cd hosts/cpp
CXX=clang++ meson setup build   # CXX=g++ (14+) also builds; without CXX, meson picks gcc.
                                # Sanitizers: -Db_sanitize=address,undefined
ninja -C build -j6           # cap the parallelism: a full build is memory-hungry
build/core_test              # also platform_test, services_test, bridge_test, engine_test,
                             # contract_test, pick_test, main_test, ipc_test (no display);
                             # layer checks: meson test
```

- Tests needing a display (`ui_test`, `widgets_test`, `app_test`, the smoke and perf scripts) run in
  headless Sway: `tools/bench/run.sh <command>` from the repository root.
- The JS conformance suite runs on this host as on the Rust one:
  `tools/bench/run.sh tests/js/run.py hosts/cpp/build/main/lunebar`.
- CI builds with gcc and clang, ASan/UBSan, TSan and clang-tidy (`-warnings-as-errors`), and runs
  the smoke and perf scripts (`cpp-smoke`). `tools/tsan.supp` and `tools/lsan.supp` list what GLib
  and GIO cause; a suppression names the narrowest frame and says what it hides.
- gcc and clang disagree: gcc needs `[[maybe_unused]] const auto x = write(...)` for an ignored
  result and warns about shadowed lambda parameters at `-Wshadow`; build both before pushing a
  change in an area you can't reproduce.
