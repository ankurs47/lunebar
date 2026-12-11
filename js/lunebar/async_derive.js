// Async derives (api.md, "Async derives"): `bar.derive` with a generator, and the base of polls.
// A source whose start runs `fn` inside an effect, so the effect's rules hold: reads before the
// first `yield` are tracked, a change cancels the run going on (its calls aborted, its `finally`
// run) and starts a new one, and a pending read ends the run quietly until the value arrives.
import { Effect } from './effect.js';
import { on_cleanup } from './owner.js';
import { is_abort, report } from './report.js';
import { PENDING, State } from './signal.js';
import { Source } from './source.js';
import { invoke } from './task.js';

/**
 * A signal of what a generator last returned, re-run while read: `bar.derive(function* ...)`.
 *
 * @template [T=any]
 * @extends {Source<T>}
 */
export class AsyncDerive extends Source {
    /**
     * The last run's failure, or `null` since the last success.
     *
     * @type {State<any>} an Error usually, but anything can be thrown
     */
    error = new State(null);
    /**
     * When the last run succeeded, in ms since the epoch; pending until one does.
     *
     * @type {State<number>}
     */
    updated = new State(/** @type {number} */ (/** @type {unknown} */ (PENDING)));
    /** @internal When the last run failed, in ms since the epoch, for `status:`'s tooltip. */
    failed_at = 0;
    /** @internal Bumped to ask for a run: the effect reads it. */
    asked = new State(0);
    /** @internal Counts runs, so only the latest one's result lands. */
    runs = 0;
    /** @internal @type {Effect | null} the running effect, while read */
    runner = null;
    /** @internal */
    what = 'an async derive';
    /** @internal @type {() => unknown} */
    fn;

    /**
     * @internal
     * @param {() => unknown} fn a generator function, or any function a run may call
     * @param {{ init?: T, linger?: number | string }} opts
     */
    constructor(fn, { init, linger }) {
        super({ init, linger, start: () => this.begin() });
        this.fn = fn;
    }

    /** Runs it again now (in the next flush) while read; bound, so it can be a handler. */
    refresh = () => {
        if (this.runner) this.asked.update((n) => n + 1);
    };

    // Under the source's own owner, as it starts.
    /** @internal */
    begin() {
        // The source's owner, not the runner, which is cleared before each run.
        on_cleanup(() => {
            this.runner = null;
        });
        this.start_runner();
    }

    /** @internal Starts the effect that runs `fn`, under the source's owner, while it runs. */
    start_runner() {
        const owner = this.running;
        if (!owner || this.runner) return;
        /** @type {Effect} */
        const runner = owner.run(() => new Effect(() => this.attempt(runner), this.what));
        this.runner = runner;
        runner.execute();
    }

    /**
     * One run, under `runner` (cleared before each): tracked up to its first `yield`.
     *
     * @internal
     * @param {Effect} runner
     */
    attempt(runner) {
        this.asked.get();
        this.start_run(runner);
    }

    /** @internal @param {Effect} runner */
    start_run(runner) {
        const run = ++this.runs;
        invoke(runner, this.fn).then(
            (value) => run === this.runs && this.succeed(value),
            (e) => run === this.runs && e !== PENDING && this.fail(e),
        );
    }

    /** @internal @param {any} value */
    succeed(value) {
        this.set(value);
        this.error.set(null);
        this.updated.set(Date.now());
    }

    /**
     * Sets `error`, logging only the first of a streak of failures. An abort is the run's own
     * cancellation, not a failure.
     *
     * @internal
     * @param {unknown} e
     */
    fail(e) {
        if (is_abort(e)) return;
        if (this.error.peek() === null) report(e, this.what);
        this.failed_at = Date.now();
        this.error.set(e);
    }
}
