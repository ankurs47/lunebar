// Durations and timers (api.md, "Time and polling"). Durations are seconds, as a number (`5`) or a
// string with a unit (`'500ms'`, `'2m'`); timers stop with the owner they were made in.

import { seconds } from '../core/duration.js';
import { AbortError } from '../core/host.js';
import { argument, interval } from '../validate/arguments.js';
import { callback, duration as duration_check } from '../validate/checks.js';
import { current_owner } from './owner.js';
import { call } from './task.js';

/**
 * `await bar.sleep(s)`: resolves after `s`; rejects with an AbortError when its owner is disposed
 * first.
 *
 * @param {number | string} duration
 * @returns {Promise<void>}
 */
export function sleep(duration) {
    const ms = seconds(argument('bar.sleep', duration_check, duration)) * 1000;
    const owner = current_owner();
    if (owner.disposed) return Promise.reject(new AbortError());
    return new Promise((resolve, reject) => {
        const timer = setTimeout(() => {
            forget();
            resolve();
        }, ms);
        const forget = owner.on_cleanup(() => {
            clearTimeout(timer);
            reject(new AbortError());
        });
    });
}

/**
 * `bar.after(s, fn)`: runs `fn` once after `s`, unless its owner is disposed first. Returns a
 * function that cancels it.
 *
 * @param {number | string} duration
 * @param {() => unknown} fn may be a generator
 */
export function after(duration, fn) {
    const ms = seconds(argument('bar.after', duration_check, duration, 'the delay')) * 1000;
    argument('bar.after', callback, fn, 'what to run');
    const owner = current_owner();
    const timer = setTimeout(() => {
        forget();
        call(owner, 'a timer', fn);
    }, ms);
    const forget = owner.on_cleanup(() => clearTimeout(timer));
    return () => {
        clearTimeout(timer);
        forget();
    };
}

/**
 * `bar.every(s, fn)`: runs `fn` every `s` until its owner is disposed. Returns a function that
 * stops it.
 *
 * @param {number | string} duration
 * @param {() => unknown} fn may be a generator
 */
export function every(duration, fn) {
    const ms = seconds(argument('bar.every', interval, duration, 'the interval')) * 1000;
    argument('bar.every', callback, fn, 'what to run');
    const owner = current_owner();
    const timer = setInterval(() => call(owner, 'a timer', fn), ms);
    const forget = owner.on_cleanup(() => clearInterval(timer));
    return () => {
        clearInterval(timer);
        forget();
    };
}

export { seconds } from '../core/duration.js';
export { within } from '../core/within.js';
