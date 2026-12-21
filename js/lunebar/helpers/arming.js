// Confirm by a second press (api.md, "Arming"): `bar.arming({ timeout })` for an action that
// mustn't run on one stray click (restart, shut down). The first press of a key arms it; a second
// within the timeout runs it. One key is armed at a time, so a list arms one row and a lone button
// uses any key. Its timers belong to the owner it was made in: made in a dropdown's function, it's
// freed, and so disarmed, when the dropdown closes.

import { current_owner } from '../reactive/owner.js';
import { State } from '../reactive/signal.js';
import { seconds } from '../reactive/time.js';
import { argument, check_options, interval } from '../validate/arguments.js';
import { callback, string } from '../validate/checks.js';
import { progress } from '../widgets/primitives/progress.js';

/** How often the draining line moves, in ms. */
const TICK = 30;

/**
 * @typedef {object} Arming
 * @property {State<string | null>} armed the armed key, or `null`
 * @property {(key: string, run: () => unknown) => unknown} press runs `run` if `key` is armed
 *   (returning its result), else arms `key`
 * @property {() => void} disarm
 * @property {(key: string) => import('../widgets/runtime/blueprint.js').Blueprint} line a line that drains
 *   over the timeout while `key` is armed, hidden otherwise
 */

/**
 * `bar.arming({ timeout })`: `timeout` is 3 s by default.
 *
 * @param {{ timeout?: number | string }} [options]
 * @returns {Arming}
 */
export function arming(options = {}) {
    const { timeout = 3 } = check_options('bar.arming', { timeout: interval }, options);
    const ms = seconds(timeout) * 1000;
    const armed = /** @type {State<string | null>} */ (new State(null));
    const left = new State(1);
    let stop = () => {};
    const disarm = () => {
        stop();
        armed.set(null);
    };
    /** @param {string} key */
    const arm = (key) => {
        stop();
        const until = Date.now() + ms;
        const tick = setInterval(() => left.set(Math.max(0, (until - Date.now()) / ms)), TICK);
        const end = setTimeout(disarm, ms);
        stop = () => {
            clearInterval(tick);
            clearTimeout(end);
            stop = () => {};
        };
        left.set(1);
        armed.set(key);
    };
    current_owner().on_cleanup(() => stop());
    return {
        armed,
        press(key, run) {
            argument('arming.press', string, key, 'the key');
            argument('arming.press', callback, run, 'what to run');
            if (armed.peek() !== key) return arm(key);
            disarm();
            return run();
        },
        disarm,
        line: (key) =>
            progress(left, {
                max: 1,
                tone: 'danger',
                class: 'arming_line',
                visible: armed.map((k) => k === key),
            }),
    };
}
