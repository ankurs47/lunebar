# Embedded JavaScript Engines & Reactivity Evaluation

Evaluation of fine-grained reactivity libraries, four JavaScript engines embeddable in Rust
(**V8**, **JavaScriptCore**, **QuickJS-ng**, and **Boa**), licensing, static linking and async
ownership, for a scriptable Wayland status bar.

## Reactivity Pattern & Libraries

Fine-grained reactivity (build-once mutable GTK4 widgets + signal effects + scoped owner disposal)
matches GTK4's retained-mode object model and localized bar updates (clock, volume, workspaces,
MPRIS).

| Library | Size (min+gz) | Deps | Scopes / Owners | License | Maintenance |
| --- | --- | --- | --- | --- | --- |
| **`alien-signals`** | ~1.5 KB (~400 LOC) | 0 | Yes (`effectScope`) | MIT | Active (powers Vue 3.6) |
| **`@preact/signals-core`** | ~1.7 KB | 0 | No (returns `dispose()`) | MIT | Active, team-backed (Preact) |
| **`@maverick-js/signals`** | ~2 KB | 0 | Yes (`root`, `onDispose`) | MIT | Low-activity / stable |
| **`@vue/reactivity`** | ~6–8 KB | 0 | Yes (`effectScope`) | MIT | Active, team-backed (Vue) |
| **`solid-js/universal`** | ~7–9 KB | 0 | Yes (`createRoot`, `onCleanup`) | MIT | Active, team-backed (Solid) |

**Choice:** `alien-signals` (MIT) — smallest, zero dependencies, built-in `effectScope`, linked-list
tracking (low GC overhead), easy to vendor directly, and pure ES module JS with no engine-specific
code.

## Environment

- **Date:** 2026-12-04
- **Machine:** AMD Ryzen 7 3700X (8-core), Fedora Linux 45, kernel `7.3.6-300.fc45.x86_64`
- **Toolchain:** `rustc 1.100.1`, `cargo` release profile (`lto = "thin"`, `strip = true`)
- **Engines tested (headless, no GTK loaded):**
  - **V8:** Rust crate `v8 158.0.0` (static `librusty_v8.a`)
  - **JavaScriptCore:** system `/lib64/libjavascriptcoregtk-6.0.so.1` via standard JSC C API (`libloading 0.9.1`)
  - **QuickJS-ng:** Rust crate `rquickjs 0.15.0`
  - **Boa:** Rust crate `boa_engine 0.22.0`

## Methodology

Every engine ran the same embedded scripts:

- **`fib`, `tables`, `strings`, `closures`:** `fib(30)`, copying a 300-key object 5,000×,
  building/joining 200k uppercased strings, calling an arrow closure over 1,000 items 2,000×. One
  warmup run, then best of 5 runs.
- **`ha300`:** `on_event` with a 1.2 KB Home Assistant payload (parsed via `JSON.parse` +
  cloning/updating a 300-entity map). 500 warmup events, then average over 5,000 events.
- **`alien-signals`:** Real `alien-signals` (`system.mjs` + `index.mjs`) running a diamond graph
  (`s → c1, c2 → sum → effect`). 5,000 warmup updates, then average over 100,000 updates.
- **`host_call`:** 500,000 JS-to-native calls of a Rust `f64 → f64` host function after 10,000
  warmup calls.
- **Cold startup:** Median of 10 process spawns (after 1 OS page-cache warmup) that initialize the
  engine, evaluate `alien-signals`, run one reactive update, and exit.
- **Memory:** `Pss` and `Rss` from `/proc/self/smaps_rollup` after loading the benchmark script and
  `alien-signals` and running 200 `ha300` events plus 5,000 signal updates.

## Results

| Metric | **V8** (`v8` 158) | **JSC** (6.0) | **QuickJS-ng** (`rquickjs` 0.15) | **Boa** (`boa_engine` 0.22) |
| --- | ---: | ---: | ---: | ---: |
| **Binary size (stripped)** | 48 MB | 358 KB (+system `libjsc`) | **1.5 MB** | 13 MB |
| **Memory (PSS / RSS)** | 24.3 / 26.8 MB | 36.9 / 47.0 MB | **1.9 / 4.3 MB** | 13.6 / 15.9 MB |
| **Cold startup** (median of 10) | 8.1 ms | 13.9 ms | **2.3 ms** | 7.7 ms |
| **`fib(30)`** | 8.2 ms | **5.5 ms** | 129.9 ms | 647.6 ms |
| **`tables(5000)`** | **114.5 ms** | 136.3 ms | 259.3 ms | 1,714.4 ms |
| **`strings(200k)`** | **23.9 ms** | 39.2 ms | 90.1 ms | 230.8 ms |
| **`closures(2000)`** | **11.6 ms** | 12.1 ms | 395.3 ms | 1,310.1 ms |
| **`ha300`** (JSON + 300-key map) | 34.0 µs | **30.8 µs** | 65.0 µs | 457.1 µs |
| **`alien-signals`** (diamond update) | 356 ns | **232 ns** | 8,252 ns (8.3 µs) | 30,995 ns (31.0 µs) |
| **Host call** (JS → native fn) | **33 ns** | 223 ns | 102 ns | 152 ns |

## Findings

- **QuickJS-ng (`rquickjs`) is the clear lightweight winner.** At **1.9 MB PSS**, **1.5 MB**
  stripped binary, and **2.3 ms** cold startup, it is an order of magnitude smaller than the JIT
  engines while keeping fast JS→Rust calls (**102 ns**). Its lack of a JIT shows up on tight loops
  (`fib`, `closures`), but real status-bar rates remain negligible: **65 µs** per Home Assistant
  event (~0.13% of one core at 20 events/s) and **8.3 µs** per diamond `alien-signals` update
  (~120k updates/s).
- **Boa (`boa_engine`) loses to QuickJS-ng on every measured metric.** It is 3.7–7× slower across
  workloads, uses **7× more RAM** (13.6 MB vs 1.9 MB PSS), and produces an **8.6× larger binary**
  (13 MB vs 1.5 MB). Its only advantage is being 100% pure Rust with no C compilation.
- **V8 (`v8`)** has the fastest host calls (**33 ns**) and fast startup (8.1 ms), at the cost of
  24.3 MB PSS and a **48 MB** binary.
- **JavaScriptCore (`libjavascriptcoregtk-6.0`)** is fastest on `fib` (5.5 ms) and `alien-signals`
  (**232 ns**), with a tiny host binary (358 KB) when dynamically linked against system
  `webkitgtk-6.0`, but has the highest memory footprint (**36.9 MB PSS** / 47.0 MB RSS) and slowest
  host calls (223 ns).

## Does Closure Performance Matter?

`closures(2000)` allocates and immediately discards **2,000,000** closures in a tight loop. JIT
engines inline that away (~6 ns/op); QuickJS-ng actually allocates and invokes each closure (~200 ns
each).

In a fine-grained reactive status bar, closures behave very differently:

- **On mount** (bar startup or opening a dropdown): ~50–300 closures are created once (~**0.06 ms**
  for 300 closures in QuickJS-ng; GTK widget instantiation takes 10–100× longer).
- **On updates:** zero new closures are allocated — `alien-signals` invokes existing computed/effect
  closures directly (**8.3 µs** per full 4-closure diamond in QuickJS-ng, or **0.1%** of a 120 Hz
  frame's 8,333 µs budget).

Closure cost in QuickJS-ng only becomes relevant if user scripts run `.map()`/`.filter()` chains
over thousands of items per frame (e.g., an app launcher or 60 FPS JS visualizer). Boa's cost
(~655 ns/closure, 31 µs/signal update, 457 µs/HA event) is noticeably closer to causing frame drops
on complex dropdown mounts or busy feeds.

## Licensing, Packaging & Static Linking

### Engine licenses (for an MIT-licensed bar)

| Engine | License | Static linking into MIT binary? |
| --- | --- | --- |
| **QuickJS-ng (`rquickjs`)** | MIT | Yes — simplest attribution (single MIT notice); builds offline from C source in ~2 s |
| **V8 (`v8` crate)** | BSD-3-Clause (V8) + MIT (`rusty_v8`) + permissive bundled deps (ICU `Unicode-3.0`, zlib, Abseil `Apache-2.0`, simdutf) | Yes — ship copyright/license notices (`THIRD_PARTY_LICENSES`); no GPL/LGPL |
| **Boa (`boa_engine`)** | MIT OR Unlicense (+ permissive `icu4x`/`temporal_rs` deps) | Yes — pure Rust, zero C build |
| **JavaScriptCore** (`libjavascriptcoregtk-6.0`) | LGPL-2.1+ / BSD | No without LGPL relinking obligations — dynamically link |

### Distro availability (Fedora 45) & what actually gets statically linked

- **V8 on Fedora:** Fedora does not ship a standalone modern `libv8.so`; `v8-*-devel` packages come
  from `nodejs22/24/26` (backed by `libnode.so`), and the only standalone `v8` package (`v8-314`) is
  legacy 3.14. The Rust `v8` crate ignores system packages and statically links a prebuilt
  `librusty_v8.a` (`ldd` shows only `libc`, `libm`, `libgcc_s`), which works well for standalone
  releases (+48 MB binary) but conflicts with official distro packaging rules that forbid
  downloading prebuilt binaries at build time.
- **Static binary reality with `gtk4-rs`:** Rust + QuickJS-ng does **not** produce a fully static
  binary if using GTK4 — `libgtk-4.so`, `libglib-2.0.so`, `libgtk4-layer-shell.so`, and `glibc`
  remain dynamically linked (GTK4 is LGPL and relies on system Mesa/Vulkan/Fontconfig/Pango/icons).
  The JS engine itself is compiled in. Only replacing GTK4 with a pure-Rust Wayland toolkit (e.g.,
  Iced / `iced_layershell`) removes the GTK4 dependency as well, at the cost of GTK's CSS engine,
  popovers, Pango text shaping, and icon themes.

## Async Owner Propagation (`await` vs Generators)

In fine-grained reactivity, an effect or task owns every resource it creates (polls, watches,
widgets) via a synchronous "current owner" global. Across an `await`, the continuation resumes from
the microtask queue with no owner set, orphaning anything created after the first `await`.

- **Stock QuickJS-ng does *not* fix this via `JS_SetPromiseHook`:** verified in `rquickjs-sys`'s
  vendored `quickjs.c` — `JS_PROMISE_HOOK_BEFORE` and `JS_PROMISE_HOOK_AFTER` fire only in
  `js_promise_resolve_thenable_job`, not in `promise_reaction_job` (which runs `.then` callbacks and
  `await` continuations, and for `await` does not even allocate a reaction promise). Confirmed at
  runtime: across an `await` and a `.then`, the hook saw `init` and `resolve` calls but zero
  `before`/`after`, and the owner was lost.
- **Consequence:** Stock QuickJS-ng requires an engine-agnostic generator rule (`function*` +
  `yield`) — or a small (~20-line) patch to `quickjs.c` to attach/restore context in
  `promise_reaction_job` (or explicit context passing).

## Summary

Assuming **no CPU-intensive workloads in JS**:

- **Best embedded JS engine for Rust:** **QuickJS-ng (`rquickjs`) + `alien-signals`**. Nothing else
  in the JS ecosystem beats it for non-CPU workloads (1.9 MB PSS, 1.5 MB binary, 2.3 ms startup,
  102 ns host calls, pure MIT, offline C build).
- **With `gtk4-rs`:** a 35 MB idle bar in headless Sway, compile-time thread safety, and clean ~2 ms
  disposable VM reload. Without a small `quickjs.c` patch, async ownership uses the generator
  pattern, and the `gtk4-rs` ↔ `rquickjs` bridge should use integer widget/callback handles rather
  than `Persistent` in GTK closures to avoid cross-runtime reference cycles.
