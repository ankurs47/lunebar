// Running the callbacks Lunebar is given (api.md, "Reactivity"). A callback that waits more than
// once is a generator: Lunebar runs it as a task, resuming it with each yielded value with its
// owner set, so everything it starts belongs to that owner however many waits come before.
// Disposing the owner ends the task with `return()`: nothing after the pending `yield` runs.
import { AbortError } from '../core/host.js';
import { report } from '../core/report.js';
import { is_thenable, PENDING } from './signal.js';

/**
 * Calls `fn(...args)` under `owner`, as Lunebar calls every callback: a generator it returns runs
 * as a task of `owner`, and a throw or rejection is reported as `what`'s. A pending read (before a
 * task's first `yield`) ends the run quietly: what it read re-runs it. Returns what `fn`
 * returned, or a Promise of the task's result.
 *
 * @param {import('./owner.js').Owner} owner
 * @param {string} what for the log: `'an effect'`
 * @param {Function} fn config code's function, as it gave it
 * @param {...any} args
 */
export function call(owner, what, fn, ...args) {
    // Reported under `owner`, so a custom service's errors are filed under its name.
    const failed = (/** @type {unknown} */ e) => {
        if (e !== PENDING) owner.run(() => report(e, what));
    };
    let result;
    try {
        result = owner.run(() => fn(...args));
        if (is_generator(result)) result = run_task(result, owner);
    } catch (e) {
        failed(e);
        return undefined;
    }
    if (is_thenable(result)) result.then(undefined, failed);
    return result;
}

/**
 * `fn(...args)` under `owner`, as a Promise of its result: a generator it returns runs as a task of
 * `owner`, and a throw rejects. What a failure means is the caller's.
 *
 * @param {import('./owner.js').Owner} owner
 * @param {Function} fn
 * @param {unknown[]} [args]
 * @returns {Promise<any>}
 */
export function invoke(owner, fn, args = []) {
    try {
        const result = owner.run(() => fn(...args));
        return Promise.resolve(is_generator(result) ? run_task(result, owner) : result);
    } catch (e) {
        return Promise.reject(e);
    }
}

/**
 * Runs `generator` as a task of `owner`, its first step now. Each yielded value is awaited, and the
 * generator resumed with it (or the error thrown into it) under `owner`. Resolves with what it
 * returns; rejects with what it throws, or an `AbortError` when `owner` is disposed first.
 *
 * @param {Generator} generator
 * @param {import('./owner.js').Owner} owner
 * @returns {Promise<any>}
 */
export function run_task(generator, owner) {
    return new Promise((resolve, reject) => {
        new Task(generator, owner, resolve, reject).step('next');
    });
}

/** One running generator and the Promise of its result. */
class Task {
    done = false;
    /** Whether a step is running now. */
    running = false;

    /**
     * @param {Generator} generator
     * @param {import('./owner.js').Owner} owner
     * @param {(value: any) => void} resolve
     * @param {(error: unknown) => void} reject
     */
    constructor(generator, owner, resolve, reject) {
        this.generator = generator;
        this.owner = owner;
        this.resolve = resolve;
        this.reject = reject;
        this.forget = owner.on_cleanup(() => this.cancel());
    }

    /**
     * Resumes the generator with `arg`, or throws it in, and waits for what it yields next.
     *
     * @param {'next' | 'throw'} method
     * @param {unknown} [arg]
     */
    step(method, arg) {
        if (this.done) return;
        let r;
        try {
            this.running = true;
            r = this.owner.run(() => this.generator[method](arg));
        } catch (e) {
            this.finish();
            this.reject(e);
            return;
        } finally {
            this.running = false;
        }
        if (r.done) {
            this.finish();
            this.resolve(r.value);
            return;
        }
        Promise.resolve(r.value).then(
            (v) => this.step('next', v),
            (e) => this.step('throw', e),
        );
    }

    finish() {
        this.done = true;
        this.forget();
    }

    // The owner went first: the generator's `finally` blocks run, and nothing after them. When the
    // step running now disposed the owner, the generator is ended once that step yields.
    cancel() {
        if (this.done) return;
        this.done = true;
        if (this.running) queueMicrotask(() => this.end());
        else this.end();
        this.reject(new AbortError());
    }

    end() {
        try {
            this.generator.return(undefined);
        } catch (e) {
            this.owner.run(() => report(e, "a cancelled task's finally block"));
        }
    }
}

/**
 * @param {unknown} value
 * @returns {value is Generator}
 */
export function is_generator(value) {
    return Object.prototype.toString.call(value) === '[object Generator]';
}

/**
 * Whether `fn` is a `function*`.
 *
 * @param {unknown} fn
 * @returns {fn is () => Generator}
 */
export function is_generator_function(fn) {
    return typeof fn === 'function' && fn.constructor.name === 'GeneratorFunction';
}
