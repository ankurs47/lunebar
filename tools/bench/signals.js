// Reactive engine benchmark (#127): memory per signal and per derive, and update throughput.
// Run: builddir/src/lunebar --test tools/bench/signals.js
import GLib from 'gi://GLib';
import { flush } from 'resource:///dev/lunebar/js/lunebar/effect.js';
import { derive, effect, state } from 'resource:///dev/lunebar/js/lunebar/index.js';
import { Owner, root } from 'resource:///dev/lunebar/js/lunebar/owner.js';
import System from 'system';

const N = 100_000;

function rss_bytes() {
    const [, bytes] = GLib.file_get_contents('/proc/self/statm');
    const pages = Number(new TextDecoder().decode(bytes).split(' ')[1]);
    return pages * 4096;
}

/** Bytes per item that `make(i)` keeps alive, over N items. */
function bytes_per(make) {
    System.gc();
    const before = rss_bytes();
    const kept = [];
    for (let i = 0; i < N; i++) kept.push(make(i));
    System.gc();
    const per = (rss_bytes() - before) / N;
    kept.length = 0;
    return Math.round(per);
}

/** Milliseconds per round of `step`, best of 5 runs of `rounds`. */
function ms_per(rounds, step) {
    let best = Infinity;
    for (let run = 0; run < 5; run++) {
        const t = GLib.get_monotonic_time();
        for (let i = 0; i < rounds; i++) step(i);
        best = Math.min(best, (GLib.get_monotonic_time() - t) / 1000 / rounds);
    }
    return best.toFixed(3);
}

/** Runs `fn` under a fresh owner, disposed after. */
function owned(fn) {
    const owner = new Owner(root);
    try {
        return owner.run(fn);
    } finally {
        owner.dispose();
    }
}

const results = {};

results.state_bytes = bytes_per((i) => state(i));
results.derive_unread_bytes = owned(() => {
    const s = state(1);
    return bytes_per(() => {
        const d = derive(() => s.get() + 1);
        d.get();
        return d;
    });
});
results.derive_watched_bytes = owned(() => {
    const s = state(1);
    return bytes_per(() => {
        const d = derive(() => s.get() + 1);
        effect(() => d.get());
        return d;
    });
});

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

results.chain_1000_ms = owned(() => {
    const s = state(0);
    let last = s;
    for (let i = 0; i < 1000; i++) {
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

print(JSON.stringify(results));
