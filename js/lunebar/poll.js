// `bar.poll` (api.md, "Time and polling"): a signal of a function's latest result, re-run every
// interval while something reads it. Stopped, it keeps its last value; read again when that value
// is older than the interval, it runs at once. Runs never overlap, and a failure keeps the last
// value, is logged once per run of failures, and is the `error` signal until a run succeeds.
import GLib from 'gi://GLib';
import { Owner, on_cleanup } from './owner.js';
import { report } from './report.js';
import { State } from './signal.js';
import { Source } from './source.js';
import { is_generator, run_task } from './task.js';
import { seconds } from './time.js';

/** Now, in seconds: wall-clock for aligned polls, which tick on its multiples; else monotonic. */
function now(/** @type {boolean} */ align) {
    return (align ? GLib.get_real_time() : GLib.get_monotonic_time()) / 1e6;
}

export class Poll extends Source {
    /** The last failure, or `null` since the last success. */
    error = new State(null);
    /** When the last run started, by `now(this.align)`. */
    last_run = -Infinity;
    timer = 0;
    /** Whether a run is going. */
    busy = false;
    /** Whether `refresh()` came during a run, which asks for another. */
    again = false;

    /**
     * @param {number | string} every
     * @param {() => unknown} fn may be a generator or async
     * @param {{ init?: any, align?: boolean }} opts
     */
    constructor(every, fn, { init = null, align = false }) {
        super({ init, start: () => this.begin() });
        this.every = seconds(every);
        if (this.every === 0) throw new Error("poll: the interval can't be 0");
        this.fn = fn;
        this.align = align;
    }

    /** Runs now: at once while read, else as soon as something reads it. */
    refresh() {
        if (!this.running) this.last_run = -Infinity;
        else if (this.busy) this.again = true;
        else this.tick();
    }

    // Under the source's own owner, as it starts.
    begin() {
        on_cleanup(() => this.halt());
        this.schedule();
    }

    halt() {
        clearTimeout(this.timer);
        this.timer = 0;
        this.busy = false;
        this.again = false;
    }

    schedule() {
        clearTimeout(this.timer);
        this.timer = 0;
        const due = this.again ? 0 : this.due_in();
        this.again = false;
        if (due === 0) this.tick();
        // Rounded up, and a millisecond late for aligned polls, so a tick lands past its multiple.
        else
            this.timer = setTimeout(
                () => this.tick(),
                Math.ceil(due * 1000) + (this.align ? 1 : 0),
            );
    }

    /** Seconds until the next run: an interval after the last, or the next wall-clock multiple. */
    due_in() {
        const t = now(this.align);
        if (!this.align) return Math.max(0, this.last_run + this.every - t);
        const boundary = Math.floor(t / this.every) * this.every;
        return this.last_run < boundary ? 0 : boundary + this.every - t;
    }

    tick() {
        clearTimeout(this.timer);
        this.timer = 0;
        const owner = this.running;
        if (!owner || this.busy) return;
        this.busy = true;
        this.last_run = now(this.align);
        const run = new Owner(owner);
        start_run(run, this.fn)
            .then(
                (value) => this.running === owner && this.succeed(value),
                (e) => this.running === owner && this.fail(e),
            )
            .finally(() => {
                run.dispose();
                if (this.running !== owner) return;
                this.busy = false;
                this.schedule();
            });
    }

    /** @param {any} value */
    succeed(value) {
        this.set(value);
        this.error.set(null);
    }

    /** @param {unknown} e */
    fail(e) {
        if (e instanceof Error && e.name === 'AbortError') return;
        if (this.error.peek() === null) report(e, 'a poll');
        this.error.set(e);
    }
}

/**
 * `fn()` under `run`, as a Promise of its result: a generator runs as a task of `run`.
 *
 * @param {Owner} run
 * @param {() => unknown} fn
 * @returns {Promise<unknown>}
 */
function start_run(run, fn) {
    try {
        const result = run.run(fn);
        return Promise.resolve(is_generator(result) ? run_task(result, run) : result);
    } catch (e) {
        return Promise.reject(e);
    }
}

/**
 * `bar.poll(every, fn, { init, align })`.
 *
 * @param {number | string} every
 * @param {() => unknown} fn
 * @param {{ init?: any, align?: boolean }} [opts]
 */
export function poll(every, fn, opts = {}) {
    return new Poll(every, fn, opts);
}
