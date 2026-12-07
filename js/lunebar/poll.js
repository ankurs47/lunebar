// `bar.poll` (api.md, "Time and polling"): a signal of a function's latest result, re-run every
// interval while something reads it. Stopped, it keeps its last value; read again when that value
// is older than the interval, it runs at once. Runs never overlap, and a failure keeps the last
// value, is logged once per run of failures, and is the `error` signal until a run succeeds.
import { exec } from './exec.js';
import { forget, host, once } from './host.js';
import { Owner, on_cleanup } from './owner.js';
import { parser } from './parse.js';
import { report } from './report.js';
import { State } from './signal.js';
import { Source } from './source.js';
import { is_generator, run_task } from './task.js';
import { seconds } from './time.js';
import { is_command } from './widgets/props.js';

/** Now, in seconds: wall-clock for aligned polls, which tick on its multiples; else monotonic. */
function now(/** @type {boolean} */ align) {
    return (align ? host.real_us() : host.monotonic_us()) / 1e6;
}

/** The signal `bar.poll` returns: a source re-run every interval while read, with its `error`. */
export class Poll extends Source {
    /** The last failure, or `null` since the last success. */
    error = new State(null);
    /** When the last run started, by `now(this.align)`. */
    last_run = -Infinity;
    /** Cancels the pending tick's timer. */
    cancel_timer = () => {};
    /** Whether a run is going. */
    busy = false;
    /** Whether `refresh()` came during a run, which asks for another. */
    again = false;
    /** The longest interval a server asked for in the last run (`X-Poll-Interval`), in seconds. */
    asked = 0;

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
        this.cancel_timer();
        this.busy = false;
        this.again = false;
    }

    schedule() {
        this.cancel_timer();
        const due = this.again ? 0 : this.due_in();
        this.again = false;
        if (due === 0) this.tick();
        else this.cancel_timer = start_timer(due, this.align || this.every < 1, () => this.tick());
    }

    /** Seconds until the next run: an interval after the last, or the next wall-clock multiple. */
    due_in() {
        const t = now(this.align);
        const every = Math.max(this.every, this.asked);
        if (!this.align) return Math.max(0, this.last_run + every - t);
        const boundary = Math.floor(t / every) * every;
        return this.last_run < boundary ? 0 : boundary + every - t;
    }

    tick() {
        this.cancel_timer();
        const owner = this.running;
        if (!owner || this.busy) return;
        this.busy = true;
        this.last_run = now(this.align);
        this.asked = 0;
        const run = new Owner(owner);
        runs.set(run, this);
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

// Each run's owner, to the poll it runs for.
/** @type {WeakMap<Owner, Poll>} */
const runs = new WeakMap();

/**
 * Asks the poll whose run `owner` is to wait at least `interval` seconds between runs: an HTTP
 * server's `X-Poll-Interval`. Nothing for an owner that isn't a poll's run.
 *
 * @param {Owner} owner
 * @param {number} interval
 */
export function stretch_poll(owner, interval) {
    const poll = runs.get(owner);
    if (poll) poll.asked = Math.max(poll.asked, interval);
}

/**
 * Calls `fn` once after `due` seconds; returns a function that cancels it. A precise timer is
 * rounded up to the millisecond, plus one so an aligned tick lands past its multiple. Otherwise
 * it's whole seconds through `timeout_add_seconds`, which GLib fires together with the process's
 * other such timers, so polls share wakeups (up to a second late).
 *
 * @param {number} due
 * @param {boolean} precise
 * @param {() => void} fn
 */
function start_timer(due, precise, fn) {
    let pending = true;
    const id = once(() => {
        pending = false;
        fn();
    });
    const handle = precise
        ? host.timeout(Math.ceil(due * 1000) + 1, id)
        : host.timeout_seconds(Math.ceil(due), id);
    return () => {
        if (pending) host.free(handle);
        pending = false;
        forget(id);
    };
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
 * `bar.poll(every, fn, { init, align })`, or `bar.poll(every, cmd, { init, align, parse, pick })`:
 * a command's stdout, parsed (`parse`) or reduced by jq (`pick`).
 *
 * @param {number | string} every
 * @param {(() => unknown) | string[]} fn
 * @param {{ init?: any, align?: boolean, parse?: import('./parse.js').Parse,
 *   pick?: string }} [opts]
 */
export function poll(every, fn, opts = {}) {
    if (is_command(fn)) return new Poll(every, command_run(fn, opts), opts);
    if (typeof fn !== 'function') {
        throw new Error("poll: a function, or a command like ['nproc'], to run every interval");
    }
    return new Poll(every, fn, opts);
}

/**
 * A poll's function for a command: its output, picked or parsed.
 *
 * @param {string[]} cmd
 * @param {{ parse?: import('./parse.js').Parse, pick?: string }} opts
 */
function command_run(cmd, { parse, pick }) {
    if (parse !== undefined && pick !== undefined) {
        throw new Error('poll: give parse or pick, not both');
    }
    const read = parser(parse, 'poll');
    // One wait, so `async` keeps the run's owner for the call that matters.
    return async () => {
        const result = await exec(cmd, { pick });
        return pick !== undefined ? result.picked : read(result.stdout);
    };
}
