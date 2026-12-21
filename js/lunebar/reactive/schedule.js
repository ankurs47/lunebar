// When an async derive that is a poll runs next (api.md, "Time and polling"): `bar.poll`'s
// `AsyncDerive` holds one `Schedule`, which keeps the interval, the timer and the catching up
// after a suspend. Runs never overlap: the next interval starts when a run ends.
//
// GLib's timers and the monotonic clock stop while the machine is suspended, so a schedule counts
// the time slept as waited: the wall clock gains it on the monotonic one. One waiting for its tick
// when the machine resumes reschedules then (#126).

import { host, subscribe } from '../core/host.js';
import { seconds } from './time.js';

/** @internal The clocks schedules read, in microseconds; tests stand in for them. */
export const clock = {
    real_us: () => host.real_us(),
    monotonic_us: () => host.monotonic_us(),
};

/** Now, in seconds: wall-clock for aligned schedules, which tick on its multiples; else monotonic. */
function now(/** @type {boolean} */ align) {
    return (align ? clock.real_us() : clock.monotonic_us()) / 1e6;
}

/** Wall-clock less monotonic time, in seconds: it grows by each suspend's length. */
function skew() {
    return (clock.real_us() - clock.monotonic_us()) / 1e6;
}

/**
 * What a schedule needs from the derive it paces.
 *
 * @typedef {object} Pace
 * @property {() => void} refresh runs now, or as soon as it is read
 * @property {() => boolean} live whether it is still running (its owner hasn't gone)
 */

export class Schedule {
    /** When the last run started, by `now(this.align)`. */
    #last_run = -Infinity;
    /** `skew()` when the last run started. */
    #last_skew = 0;
    /** Whether it's waiting for its next tick (not running). */
    #ticking = false;
    /** Cancels the next tick's timer. */
    #cancel_timer = () => {};
    /** The longest interval a server asked for in the last run, in seconds. */
    #server_interval = 0;
    /** @type {number} seconds */
    #every;
    /** @type {boolean} */
    #align;
    /** @type {Pace | null} */
    #pace = null;

    /**
     * @param {number | string} every above 0
     * @param {boolean} align tick on multiples of `every` by the wall clock
     */
    constructor(every, align) {
        this.#every = seconds(every);
        this.#align = align;
    }

    /** @param {Pace} pace the derive it paces; once, as the derive is made */
    attach(pace) {
        this.#pace = pace;
    }

    /** The derive starts being read; true when a run is due now, else a tick is armed. */
    start() {
        catch_up_on_resume(this);
        const due = this.due_in();
        if (due === 0) return true;
        this.#arm(due);
        return false;
    }

    /** The derive stops being read. */
    stop() {
        this.#cancel_timer();
        this.#ticking = false;
        stop_catching_up(this);
    }

    /** Makes the next `start`ed run due at once, for `refresh()`. */
    expire() {
        this.#last_run = -Infinity;
    }

    /**
     * A run starts under `runner`: no tick waits, and `stretch_poll` reaches this schedule from
     * calls made under it.
     *
     * @param {{ provide: (key: symbol, value: unknown) => void }} runner
     */
    begin_run(runner) {
        this.#cancel_timer();
        this.#ticking = false;
        this.#last_run = now(this.#align);
        this.#last_skew = skew();
        this.#server_interval = 0;
        runner.provide(SCHEDULE, this);
    }

    /** A run ended, by a value or a failure (not an abort): the next tick starts counting. */
    end_run() {
        this.#arm(this.due_in());
    }

    /** @internal The machine resumed: a waiting tick is due by the wall clock now. */
    resumed() {
        if (!this.#ticking) return;
        const due = this.due_in();
        if (due === 0) this.#pace?.refresh();
        else this.#arm(due);
    }

    /** Waits at least `interval` seconds between runs, from the next one: a server's ask. */
    stretch(/** @type {number} */ interval) {
        this.#server_interval = Math.max(this.#server_interval, interval);
    }

    /**
     * @internal Seconds until the next run: an interval after the last, counting time slept, or
     * the next multiple.
     */
    due_in() {
        const t = now(this.#align);
        const every = Math.max(this.#every, this.#server_interval);
        if (!this.#align) {
            // A wall clock set back doesn't count as time slept.
            const slept = Math.max(0, skew() - this.#last_skew);
            return Math.max(0, this.#last_run + every - t - slept);
        }
        const boundary = Math.floor(t / every) * every;
        return this.#last_run < boundary ? 0 : boundary + every - t;
    }

    /** @param {number} due seconds */
    #arm(due) {
        this.#cancel_timer();
        // A run can end after the derive stopped (its owner went before its last reader).
        if (!this.#pace?.live()) {
            this.#ticking = false;
            return;
        }
        const refresh = () => this.#pace?.refresh();
        this.#cancel_timer = start_timer(due, this.#align || this.#every < 1, refresh);
        this.#ticking = true;
    }
}

// What a run's runner provides: its schedule, found by calls made under the run, however deep
// (`bar.all` makes child owners).
const SCHEDULE = Symbol('schedule');

// The schedules running now, and the resume subscription they share while there are any.
/** @type {Set<Schedule>} */
const catching_up = new Set();
/** @type {import('../core/host.js').HostHandle | null} */
let resumes = null;

/** @param {Schedule} schedule */
function catch_up_on_resume(schedule) {
    catching_up.add(schedule);
    resumes ??= subscribe(null, 'resumes', [], resumed);
}

/** @param {Schedule} schedule */
function stop_catching_up(schedule) {
    catching_up.delete(schedule);
    if (catching_up.size > 0) return;
    resumes?.close();
    resumes = null;
}

/** @internal The machine woke from suspend: each running schedule catches up. */
export function resumed() {
    for (const schedule of catching_up) schedule.resumed();
}

/**
 * Asks the poll whose run `owner` is to wait at least `interval` seconds between runs: an HTTP
 * server's `X-Poll-Interval`. Nothing for an owner that isn't a poll's run.
 *
 * @param {import('./owner.js').Owner} owner
 * @param {number} interval
 */
export function stretch_poll(owner, interval) {
    /** @type {Schedule | undefined} */
    const schedule = owner.context(SCHEDULE);
    schedule?.stretch(interval);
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
        ? subscribe(null, 'timeout', [Math.ceil(due * 1000) + 1, false], fn)
        : subscribe(null, 'timeout', [Math.ceil(due) * 1000, true], fn);
    return () => timer.close();
}
