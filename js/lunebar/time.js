// Durations and timers (api.md, "Time and polling"). Durations are seconds, as a number (`5`) or a
// string with a unit (`'500ms'`, `'2m'`); timers stop with the owner they were made in.
import { argument, interval } from './arguments.js';
import { callback, duration as duration_check } from './checks.js';
import { AbortError } from './host.js';
import { current_owner } from './owner.js';
import { call } from './task.js';

const UNITS = { ms: 0.001, s: 1, m: 60, h: 3600 };

/**
 * @param {number | string} duration
 * @returns {number} seconds
 */
export function seconds(duration) {
    if (typeof duration === 'number' && duration >= 0) return duration;
    const match = /^(\d+(?:\.\d+)?)(ms|s|m|h)$/.exec(String(duration));
    if (!match) {
        throw new Error(
            `'${duration}' isn't a duration: give seconds, or '500ms', '5s', '2m', '1h'`,
        );
    }
    return Number(match[1]) * UNITS[/** @type {keyof typeof UNITS} */ (match[2])];
}

/**
 * `promise`, or a rejection with `error` if it hasn't settled within `limit` seconds, or with an
 * AbortError if `owner` is cleared or disposed first. However it ends, the timer and the owner's
 * cleanup are both released.
 *
 * @template T
 * @param {Promise<T> | T} promise
 * @param {number} limit
 * @param {Error} error
 * @param {import('./owner.js').Owner} [owner]
 * @returns {Promise<T>}
 */
export function within(promise, limit, error, owner) {
    if (owner?.disposed) {
        // No timer for a caller that is gone; a late rejection of `promise` is not left unhandled.
        Promise.resolve(promise).catch(() => {});
        return Promise.reject(new AbortError());
    }
    /** @type {ReturnType<typeof setTimeout> | undefined} */
    let timer;
    let forget = () => {};
    /** @type {Promise<never>} */
    const ended = new Promise((_, reject) => {
        timer = setTimeout(() => reject(error), limit * 1000);
        if (owner) forget = owner.on_cleanup(() => reject(new AbortError()));
    });
    return Promise.race([promise, ended]).finally(() => {
        clearTimeout(timer);
        forget();
    });
}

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
