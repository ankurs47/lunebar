// What the `status:` prop (widgets.md) reads from the async work it shows. A poll, an async
// derive, a plain source and an action each answer `[STATUS]()` with a `StatusReport`, so
// widgets/status.js knows none of their classes.
import { Derive } from './signal.js';

/** @typedef {'pending' | 'failed' | 'stale'} Phase */

/**
 * @typedef {object} StatusReport
 * @property {import('./signal.js').Signal<Phase | null>} phase null when it has a value and the
 *   last run didn't fail
 * @property {() => unknown} error the last failure, tracked; null when none
 * @property {() => number | null} failed_at when the last run failed, in ms since the epoch; null
 *   for work that has no "ago" (an action)
 */

/** @typedef {{ [STATUS]: () => StatusReport }} StatusProtocol */

/** The key of the method a status provider has. */
export const STATUS = Symbol('status');

/**
 * @param {unknown} v
 * @returns {v is StatusProtocol}
 */
export function has_status(v) {
    return (typeof v === 'object' || typeof v === 'function') && v !== null && STATUS in v;
}

/**
 * The phase of a signal fed by work: pending until its first value, `failed` then, `stale` once
 * it has a value the last run failed to renew.
 *
 * @param {import('./signal.js').Signal} signal
 * @param {() => unknown} error
 * @returns {import('./signal.js').Signal<Phase | null>}
 */
export function signal_phase(signal, error) {
    return new Derive(() => {
        const failed = error() !== null;
        // Tracked, so a plain source counts the widget as a reader.
        if (signal.pending.get()) return failed ? 'failed' : 'pending';
        return failed ? 'stale' : null;
    });
}

/**
 * The phase of an action: pending while running, failed after a failure; it has no value to be
 * stale.
 *
 * @param {import('./signal.js').State<boolean>} running
 * @param {import('./signal.js').State<any>} error
 * @returns {import('./signal.js').Signal<Phase | null>}
 */
export function action_phase(running, error) {
    return new Derive(() => {
        if (running.get()) return 'pending';
        return error.get() === null ? null : 'failed';
    });
}
