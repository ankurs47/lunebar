# Rust + QuickJS-ng spike

Is Rust + gtk4-rs + QuickJS-ng (`rquickjs` 0.15, QuickJS-ng 0.18) a workable replacement for
Vala + GJS? Background: `docs/research/js-engine-benchmarks.md`.

This is a layer-shell bar with a clock, the load average and a click counter on every monitor. It is
written against a handle bridge and a small owner tree, which is enough of Lunebar's shape to test
the risky parts.

## Run

```sh
cargo build --release --offline
tools/bench/run.sh spikes/rust-quickjs/target/release/lunebar-spike --test        # checks; exit status = failures
tools/bench/run.sh spikes/rust-quickjs/target/release/lunebar-spike --reload 200  # runtime rebuilds
tools/bench/run.sh spikes/rust-quickjs/target/release/lunebar-spike               # the bar
```

## Shape

- `src/engine.rs`: the runtime, embedded ES modules (alien-signals is the vendored copy in
  `js/lunebar/vendor`), console, error reports and the optional promise hook.
- `src/bridge.rs`: the handle bridge. Widgets, signal handlers and timers live in Rust tables keyed
  by `u32`. JS keeps its callbacks in its own `Map` and Rust reaches them through a single
  `dispatch(id, kind, payload)`, which is the only `Persistent` in the program. GTK closures capture
  only ids and a `Weak<Bridge>`, so no reference crosses the two heaps.
- `src/work.rs`: blocking work for the thread pool (`gio::spawn_blocking`), plus probes.
- `js/host.js`: the JS half of the bridge, plus `Owner`, `label`, `button`, `every`, `sleep`,
  `run_blocking` and the generator `task` runner.

## Results

Release build, headless Sway, one output, Ryzen 7 3700X.

| | Rust + QuickJS-ng spike | Vala + GJS (`builddir/src/lunebar`) | GJS one-clock (`gjsmin.js`) |
| --- | ---: | ---: | ---: |
| PSS / RSS (`measure.sh`, idle bar) | **35 / 86 MB** | 55 / 108 MB | 53 / 105 MB |
| Threads | 11 | 19 | 19 |
| Binary | 1.8 MB, no gjs/mozjs/soup | | |

| Check | Result |
| --- | --- |
| Signal → label via an effect | pass |
| Click handler runs before `emit_clicked` returns (re-entry) | pass, using the queue below |
| Disposing an owner frees every handle on both sides, and a `WeakRef` to a closure-captured object clears | pass |
| Blocking work runs on a worker thread and resolves a Promise; errors reject; the main loop keeps running meanwhile | pass |
| Generator task keeps its owner across waits | pass |
| Promise hook keeps the owner across `await` / `.then` | **no**: `before`/`after` never fire |
| Signal → effect → `Label.set_text` | 3.7 µs per update |
| JS → Rust host call | 125 ns |
| Fresh runtime + `main.js` + teardown (`--reload`) | 1.1 ms median. PSS grows +1.7 MB over 200 rebuilds and +2.0 MB over 400, so it levels off. QuickJS's leak `assert` at runtime teardown is compiled in and never fired. |

## Findings

1. **About 20 MB PSS saved** on a like-for-like idle bar (35 vs 55 MB). This matches the benchmark
   doc's estimate. GTK, not the engine, is now the floor.
2. **Promise hooks can't carry the owner across `await`.** In QuickJS-ng 0.18,
   `JS_PROMISE_HOOK_BEFORE`/`AFTER` fire only in `js_promise_resolve_thenable_job`. They don't fire
   in `promise_reaction_job`, which runs `.then` callbacks and `await` continuations, and `await`
   creates no derived promise. So the generator rule stays. It works unchanged, since it is plain
   JS. Patching the vendored QuickJS to fire the hooks in `promise_reaction_job` looks like about 20
   lines, but it would be a fork to carry.
3. **Re-entry is the sharp edge, not lifetimes.** In single-thread mode, `Context::with` holds a
   `RefCell` borrow. A GTK signal emitted synchronously inside a host call, such as
   `emit_clicked`, `set_text` → notify, or destroy, can't enter JS: it would panic, and a panic
   unwinding through C aborts. The bridge queues such deliveries while JS is running, and every
   host call that touches GTK flushes the queue before it returns. To JS this looks synchronous,
   but every GTK-touching host call has to remember to flush.
4. **The handle bridge removes cross-heap cycles by construction.** Leaks become "forgot to free an
   id" instead. Owners already dispose explicitly, and `live()` counts on both sides make that easy
   to test. Teardown order still matters: free every handle and the `dispatch` `Persistent` before
   dropping the runtime (`Session::drop`), or QuickJS asserts.
5. **`'js` lifetimes stayed inside `bridge.rs`.** The `host!` macro keeps each binding to one line,
   and nothing outside the bridge sees a `Ctx`. Each `w.*` primitive is still a hand-written
   binding plus its JS wrapper, with no generated `.d.ts`.
6. **Draining the job queue was trivial.** `Ctx::drain_jobs` runs at the end of every entry
   (`Bridge::enter`), so microtasks finish before control returns to GTK.
7. **Reload is cheap and clean.** A fresh runtime per reload takes about 1 ms, which GJS can't do
   (`docs/design/language.md`).

## Not covered

Dropdowns and popovers, CSS loading, D-Bus, a real service, compositor backends, error isolation
and a watchdog (an interrupt handler exists in `rquickjs`), source maps or a debugger, and a live
(non-headless) memory figure.
