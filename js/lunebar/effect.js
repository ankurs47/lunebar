// Effects and the flush (api.md, "Reactivity"). An effect runs now, then again when what it read
// changes. Sets queue the effects they notify, and one flush on the main loop, just before GTK
// draws, runs them: everything set in one callback lands in one flush and one frame.
import GLib from 'gi://GLib';
import { Owner } from './owner.js';
import { report } from './report.js';
import { sources_changed, track, unsubscribe_all } from './signal.js';
import { call } from './task.js';

// GDK_PRIORITY_REDRAW is G_PRIORITY_HIGH_IDLE + 20; the flush runs just before it.
const FLUSH_PRIORITY = GLib.PRIORITY_HIGH_IDLE + 19;
// An effect that keeps setting what it reads would otherwise flush forever.
const MAX_ROUNDS = 100;

/** @type {Set<Effect>} effects to check in the next flush, in the order they were notified */
const queue = new Set();
let scheduled = false;

/**
 * A side effect that re-runs when what it read changes. It owns what its run makes, which is
 * disposed (and its cleanups run, and a task it started cancelled) before the next run.
 */
export class Effect extends Owner {
    /** @type {Map<import('./signal.js').Signal, number>} */
    sources = new Map();
    /** @type {Set<import('./signal.js').Signal>} */
    subscriptions = new Set();
    subscribed = true;
    pure = false;

    /**
     * @param {() => unknown} fn
     * @param {string} [what] for the log when `fn` throws
     */
    constructor(fn, what = 'an effect') {
        super();
        this.fn = fn;
        this.what = what;
    }

    notify() {
        queue.add(this);
        schedule();
    }

    /** Runs again if a source really changed: a derive may have come out equal. */
    update() {
        if (!this.disposed && sources_changed(this)) this.execute();
    }

    // Reads up to a task's first `yield` (or an async function's first `await`) are tracked.
    execute() {
        this.clear();
        track(this, () => call(this, this.what, this.fn));
    }

    dispose() {
        super.dispose();
        queue.delete(this);
        unsubscribe_all(this);
    }
}

/**
 * `bar.effect(fn)`: runs `fn` now and whenever what it read changes; returns a function that stops
 * it. `fn` may be a generator or `async` function.
 *
 * @param {() => unknown} fn
 */
export function effect(fn) {
    const e = new Effect(fn);
    e.execute();
    return () => e.dispose();
}

function schedule() {
    if (scheduled) return;
    scheduled = true;
    GLib.idle_add(FLUSH_PRIORITY, () => {
        flush();
        return GLib.SOURCE_REMOVE;
    });
}

/** Runs the queued effects, and those they notify, until nothing is left. */
export function flush() {
    for (let round = 0; queue.size > 0; round++) {
        if (round === MAX_ROUNDS) {
            stop_looping_effects();
            break;
        }
        const effects = [...queue];
        queue.clear();
        for (const e of effects) e.update();
    }
    scheduled = false;
}

// The effects still queued after the last round are the ones setting what they read.
function stop_looping_effects() {
    const n = queue.size;
    for (const e of [...queue]) e.dispose();
    const message =
        n === 1
            ? 'an effect kept setting what it reads'
            : `${n} effects kept setting what they read`;
    report(new Error(`${message}; stopped after ${MAX_ROUNDS} rounds`), 'the flush');
}
