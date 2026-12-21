// Reactive engine benchmark (#127): memory per signal and per derive, and update throughput.
// Run: target/release/lunebar --test tools/bench/signals.js
import { host } from 'lunebar:/lunebar/core/host.js';
import { derive, effect, state } from 'lunebar:/lunebar/index.js';
import { flush } from 'lunebar:/lunebar/reactive/effect.js';
import { Owner, root } from 'lunebar:/lunebar/reactive/owner.js';

const N = 100_000;

/** The process's resident size in bytes, after a collection. */
function heap_bytes() {
    host.gc();
    const pages = Number(String(host.read_text('/proc/self/statm')).split(' ')[1]);
    return pages * 4096;
}

/**
 * Bytes per item that `make(i)` keeps alive, over N items.
 *
 * @param {(i: number) => unknown} make
 */
function bytes_per(make) {
    const before = heap_bytes();
    const kept = [];
    for (let i = 0; i < N; i++) kept.push(make(i));
    const per = (heap_bytes() - before) / N;
    kept.length = 0;
    return Math.round(per);
}

// Each run stops after this long, so a measurement stays well inside the 5 s a JS entry may take.
const RUN_BUDGET_US = 400_000;

/**
 * Milliseconds per round of `step`, best of 5 runs of at most `rounds` (or the run budget).
 *
 * @param {number} rounds
 * @param {(i: number) => void} step
 */
function ms_per(rounds, step) {
    let best = Infinity;
    for (let run = 0; run < 5; run++) {
        const t = host.monotonic_us();
        let done = 0;
        while (done < rounds && host.monotonic_us() - t < RUN_BUDGET_US) step(done++);
        best = Math.min(best, (host.monotonic_us() - t) / 1000 / done);
    }
    return best.toFixed(3);
}

/** Lets the main loop run: each measurement below is an entry of its own. */
const tick = () => new Promise((resolve) => setTimeout(resolve, 0));

/**
 * Runs `fn` under a fresh owner, disposed after.
 *
 * @template T
 * @param {() => T} fn
 * @returns {T}
 */
function owned(fn) {
    const owner = new Owner(root);
    try {
        return owner.run(fn);
    } finally {
        owner.dispose();
    }
}

/** @type {Record<string, unknown>} */
const results = {};

results.state_bytes = bytes_per((i) => state(i));
await tick();
results.derive_unread_bytes = owned(() => {
    const s = state(1);
    return bytes_per(() => {
        const d = derive(() => s.get() + 1);
        d.get();
        return d;
    });
});
await tick();
results.derive_watched_bytes = owned(() => {
    const s = state(1);
    return bytes_per(() => {
        const d = derive(() => s.get() + 1);
        effect(() => d.get());
        return d;
    });
});

await tick();
results.fan_1000_ms = owned(() => {
    const s = state(0);
    for (let i = 0; i < 1000; i++) {
        const d = derive(() => s.get() + i);
        effect(() => d.get());
    }
    return ms_per(200, (i) => {
        s.set(i + 1);
        flush();
    });
});

await tick();
// 200 deep: each level is about six interpreter frames, and 1000 levels overflow QuickJS-ng's
// stack limit (4 MB, hosts/rust/src/engine/quickjs/mod.rs).
results.chain_200_ms = owned(() => {
    const s = state(0);
    let last = s;
    for (let i = 0; i < 200; i++) {
        const prev = last;
        last = derive(() => prev.get() + 1);
    }
    const end = last;
    effect(() => end.get());
    return ms_per(200, (i) => {
        s.set(i + 1);
        flush();
    });
});

await tick();
results.unread_chain_100_ms = owned(() => {
    const s = state(0);
    let last = s;
    for (let i = 0; i < 100; i++) {
        const prev = last;
        last = derive(() => prev.get() + 1);
    }
    const end = last;
    return ms_per(2000, (i) => {
        s.set(i + 1);
        end.peek();
    });
});

host.print(JSON.stringify(results), false);
