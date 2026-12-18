// `bar.poll` (api.md, "Time and polling"): a signal of a function's latest result, re-run every
// interval while something reads it, and when what it read before its first `yield` changes.
// Stopped, it keeps its last value; read again when that value is older than the interval, it
// runs at once. Runs never overlap, and a failure keeps the last value, is logged once per run of
// failures, and is the `error` signal until a run succeeds.
//
// GLib's timers and the monotonic clock stop while the machine is suspended, so a poll counts the
// time slept as waited: the wall clock gains it on the monotonic one. A poll waiting for its tick
// when the machine resumes reschedules then (#126).

import { argument, argument_error, check_options, interval } from './arguments.js';
import { AsyncDerive } from './async_derive.js';
import { any, boolean, duration, is_command, string } from './checks.js';
import { exec } from './exec.js';
import { host, subscribe } from './host.js';
import { on_cleanup } from './owner.js';
import { parse_check, parser } from './parse.js';
import { is_abort } from './report.js';
import { seconds } from './time.js';

/** @typedef {import('./owner.js').Owner} Owner */

/** @internal The clocks polls read, in microseconds; tests stand in for them. */
export const clock = {
    real_us: () => host.real_us(),
    monotonic_us: () => host.monotonic_us(),
};

/** Now, in seconds: wall-clock for aligned polls, which tick on its multiples; else monotonic. */
function now(/** @type {boolean} */ align) {
    return (align ? clock.real_us() : clock.monotonic_us()) / 1e6;
}

/** Wall-clock less monotonic time, in seconds: it grows by each suspend's length. */
function skew() {
    return (clock.real_us() - clock.monotonic_us()) / 1e6;
}

/**
 * The signal `bar.poll` returns: an async derive (async_derive.js) also re-run every interval
 * while read. A run ends before the next interval starts, so ticks never overlap; a tracked change
 * or `refresh()` cancels the run going on, as it does a derive's.
 *
 * @template [T=any]
 * @extends {AsyncDerive<T>}
 */
export class Poll extends AsyncDerive {
    /** @internal */
    what = 'a poll';
    /** @internal When the last run started, by `now(this.align)`. */
    last_run = -Infinity;
    /** @internal `skew()` when the last run started. */
    last_skew = 0;
    /** @internal Whether it's waiting for its next tick (not running). */
    ticking = false;
    /** @internal Cancels the next tick's timer. */
    cancel_timer = () => {};
    /** @internal The longest interval a server asked for in the last run, in seconds. */
    server_interval = 0;
    /** @internal @type {number} seconds */
    every;
    /** @internal @type {boolean} */
    align;

    /**
     * @internal
     * @param {number | string} every above 0
     * @param {() => unknown} fn may be a generator or async
     * @param {{ init?: T, align?: boolean, linger?: number | string }} opts
     */
    constructor(every, fn, { init, align = false, linger }) {
        super(fn, { init, linger });
        this.every = seconds(every);
        this.align = align;
    }

    /** Runs now while read, else as soon as something reads it; bound. */
    refresh = () => {
        this.last_run = -Infinity;
        if (this.runner) this.asked.update((n) => n + 1);
        else this.start_runner();
    };

    // Under the source's own owner, as it starts: at once when stale, else at the next tick.
    /** @internal */
    begin() {
        on_cleanup(() => {
            this.runner = null;
            this.cancel_timer();
            this.ticking = false;
            stop_catching_up(this);
        });
        catch_up_on_resume(this);
        const due = this.due_in();
        if (due === 0) this.start_runner();
        else this.schedule(due);
    }

    /** @internal @param {import('./effect.js').Effect} runner */
    attempt(runner) {
        this.asked.get();
        this.cancel_timer();
        this.ticking = false;
        this.last_run = now(this.align);
        this.last_skew = skew();
        this.server_interval = 0;
        runner.provide(POLL, this);
        this.start_run(runner);
    }

    /** @internal @param {any} value */
    succeed(value) {
        super.succeed(value);
        this.schedule(this.due_in());
    }

    /** @internal @param {unknown} e */
    fail(e) {
        super.fail(e);
        if (!is_abort(e)) this.schedule(this.due_in());
    }

    /** @internal @param {number} due seconds */
    schedule(due) {
        this.cancel_timer();
        // A run can end after the poll stopped (its owner went before its last reader).
        if (!this.running || this.running.disposed) return;
        this.cancel_timer = start_timer(due, this.align || this.every < 1, this.refresh);
        this.ticking = true;
    }

    /** @internal The machine resumed: a waiting tick is due by the wall clock now. */
    resumed() {
        if (!this.ticking) return;
        const due = this.due_in();
        if (due === 0) this.refresh();
        else this.schedule(due);
    }

    /**
     * @internal Seconds until the next run: an interval after the last, counting time slept, or
     * the next multiple.
     */
    due_in() {
        const t = now(this.align);
        const every = Math.max(this.every, this.server_interval);
        if (!this.align) {
            // A wall clock set back doesn't count as time slept.
            const slept = Math.max(0, skew() - this.last_skew);
            return Math.max(0, this.last_run + every - t - slept);
        }
        const boundary = Math.floor(t / every) * every;
        return this.last_run < boundary ? 0 : boundary + every - t;
    }
}

// What a poll's runner provides: the poll, found by calls made under the run, however deep
// (`bar.all` makes child owners).
const POLL = Symbol('poll');

// The polls running now, and the resume subscription they share while there are any.
/** @type {Set<Poll>} */
const catching_up = new Set();
/** @type {import('./host.js').HostHandle | null} */
let resumes = null;

/** @param {Poll} poll */
function catch_up_on_resume(poll) {
    catching_up.add(poll);
    resumes ??= subscribe(null, 'resumes', [], resumed);
}

/** @param {Poll} poll */
function stop_catching_up(poll) {
    catching_up.delete(poll);
    if (catching_up.size > 0) return;
    resumes?.close();
    resumes = null;
}

/** @internal The machine woke from suspend: each running poll catches up. */
export function resumed() {
    for (const poll of catching_up) poll.resumed();
}

/**
 * Asks the poll whose run `owner` is to wait at least `interval` seconds between runs: an HTTP
 * server's `X-Poll-Interval`. Nothing for an owner that isn't a poll's run.
 *
 * @param {Owner} owner
 * @param {number} interval
 */
export function stretch_poll(owner, interval) {
    /** @type {Poll | undefined} */
    const poll = owner.context(POLL);
    if (poll) poll.server_interval = Math.max(poll.server_interval, interval);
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
    const timer = precise
        ? subscribe(null, 'timeout', [Math.ceil(due * 1000) + 1], fn)
        : subscribe(null, 'timeout_seconds', [Math.ceil(due)], fn);
    return () => timer.close();
}

/**
 * `bar.poll(every, fn, { init, align, linger })`, or `bar.poll(every, cmd, { ..., parse, pick })`:
 * a command's stdout, parsed (`parse`) or reduced by jq (`pick`).
 *
 * @param {number | string} every
 * @param {(() => unknown) | string[]} fn
 * @param {{ init?: any, align?: boolean, linger?: number | string,
 *   parse?: import('./parse.js').Parse, pick?: string }} [opts]
 */
export function poll(every, fn, opts = {}) {
    argument('bar.poll', interval, every, 'the interval');
    argument('bar.poll', work, fn, 'what to run');
    if (is_command(fn)) {
        const given = check_options('bar.poll', COMMAND_OPTIONS, opts);
        return new Poll(every, command_run(fn, given), given);
    }
    return new Poll(every, fn, check_options('bar.poll', OPTIONS, opts));
}

const OPTIONS = { init: any, align: boolean, linger: duration };
const COMMAND_OPTIONS = { ...OPTIONS, parse: parse_check, pick: string };

/** @type {import('./checks.js').Check} */
const work = (v) =>
    typeof v === 'function' || is_command(v) ? null : "a function, or a command like ['nproc']";

/**
 * A poll's function for a command: its output, picked or parsed.
 *
 * @param {string[]} cmd
 * @param {{ parse?: import('./parse.js').Parse, pick?: string }} opts
 */
function command_run(cmd, { parse, pick }) {
    if (parse !== undefined && pick !== undefined) {
        throw argument_error('bar.poll', 'give parse or pick, not both');
    }
    const read = parser(parse);
    // One wait, so `async` keeps the run's owner for the call that matters.
    return async () => {
        const result = await exec(cmd, { pick });
        return pick !== undefined ? result.picked : read(result.stdout);
    };
}
