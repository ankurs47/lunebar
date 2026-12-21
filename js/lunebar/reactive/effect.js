// Effects (api.md, "Reactivity"). An effect runs now, then again in the flush (flush.js) after
// what it read changes; alien-signals tracks the reads and queues it. Like a derive, an effect
// can't set signals while it's tracked (up to a task's first `yield`), so no effect can queue
// another and no flush can loop: signals change only from outside the graph.
import { argument } from '../validate/arguments.js';
import { callback } from '../validate/checks.js';
import { effect as alien_effect } from '../vendor/alien-signals/index.mjs';
import { Owner } from './owner.js';
import { as_observer, untracked } from './signal.js';
import { call } from './task.js';

export { flush } from './flush.js';

/**
 * A side effect that re-runs when what it read changes, for `bar.effect` and reactive props. It
 * owns what its run makes, which is disposed (and its cleanups run, and a task it started
 * cancelled) before the next run.
 */
export class Effect extends Owner {
    /** @type {(() => void) | null} stops the alien-signals effect */
    stop = null;

    /**
     * @param {() => unknown} fn
     * @param {string} [what] for the log when `fn` throws
     */
    constructor(fn, what = 'an effect') {
        super();
        this.fn = fn;
        this.what = what;
    }

    // Made outside any running effect: what owns it is the owner tree's business, not
    // alien-signals' nesting.
    execute() {
        this.stop = untracked(() => alien_effect(() => this.tracked_run()));
        if (this.disposed) this.stop();
    }

    // Reads up to a task's first `yield` (or an async function's first `await`) are tracked.
    // Returns nothing: alien-signals would call a returned function as a cleanup.
    tracked_run() {
        if (this.disposed) return;
        untracked(() => this.clear());
        as_observer(this, () => call(this, this.what, this.fn));
    }

    dispose() {
        super.dispose();
        this.stop?.();
    }
}

/**
 * `bar.effect(fn)`: runs `fn` now and whenever what it read changes; returns a function that stops
 * it. `fn` may be a generator or `async` function.
 *
 * @param {() => unknown} fn
 */
export function effect(fn) {
    argument('bar.effect', callback, fn);
    const e = new Effect(fn);
    e.execute();
    return () => e.dispose();
}
