// Actions (api.md, "Actions"): `bar.action(fn)`, work the user starts (a click joining a network),
// with its state as signals for the row that shows it. A run belongs to the owner the action was
// made in, so the caller (a handler) going doesn't stop it, and the owner going does.

import { error_text, is_abort, location, log_config } from '../core/report.js';
import { current_owner, Owner } from '../reactive/owner.js';
import { State } from '../reactive/signal.js';
import { action_phase, STATUS } from '../reactive/status_protocol.js';
import { invoke } from '../reactive/task.js';
import { argument } from '../validate/arguments.js';
import { callback } from '../validate/checks.js';

/**
 * @template {unknown[]} A
 * @template T
 * @typedef {((...args: A) => Promise<T | undefined>) & {
 *   running: State<boolean>, error: State<any>, cancel: () => void }
 *   & import('../reactive/status_protocol.js').StatusProtocol} Action
 */

/**
 * `bar.action(fn)`: a function running `fn` with its arguments, at most one run at a time. Its
 * Promise never rejects: a failure sets `error` and resolves `undefined`.
 *
 * @template {unknown[]} A
 * @template T
 * @param {(...args: A) => Generator<unknown, T, any> | Promise<T> | T} fn
 * @returns {Action<A, T>}
 */
export function action(fn) {
    argument('bar.action', callback, fn);
    const owner = current_owner();
    const running = new State(false);
    /** @type {State<any>} */
    const error = new State(null);
    /** @type {Owner | null} the run going on */
    let current = null;
    /** @param {A} args */
    const act = (...args) => {
        if (running.peek() || owner.disposed) return Promise.resolve(undefined);
        error.set(null);
        running.set(true);
        const run = new Owner(owner);
        current = run;
        return invoke(run, fn, args)
            .catch((e) => {
                if (!is_abort(e)) failed(error, e);
                return undefined;
            })
            .finally(() => {
                run.dispose();
                // A cancelled run has already given way to whatever started after it.
                if (current !== run) return;
                current = null;
                running.set(false);
            });
    };
    // Aborts the run going on, as its owner going would: its calls reject, its programs are killed.
    // The action is idle at once, so a call right after starts a new run.
    const cancel = () => {
        const run = current;
        if (!run) return;
        current = null;
        running.set(false);
        run.dispose();
    };
    const status = () => ({
        phase: action_phase(running, error),
        error: () => error.get(),
        failed_at: () => null,
    });
    return Object.assign(act, { running, error, cancel, [STATUS]: status });
}

/**
 * An action's failure: its `error`, and the log at debug level, since showing it is the row's job.
 *
 * @param {State<any>} error
 * @param {unknown} e
 */
function failed(error, e) {
    error.set(e);
    const { file, line } = location(e);
    log_config('debug', file, line, `an action failed: ${error_text(e, { stack: false })}`);
}
