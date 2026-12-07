// `bar.ipc.on(name, fn)` (ipc.md, "Custom commands"): `lunebar msg call <name> [args...]` runs
// `fn(...args)` and prints what it returns. The handler belongs to the owner it was registered in;
// the host waits 10 s for its answer.
import { callback, forget, host } from './host.js';
import { current_owner } from './owner.js';
import { is_generator, run_task } from './task.js';

/**
 * Registers `fn` for `lunebar msg call <name>`. Its arguments are strings as typed (any JSON value
 * over the raw socket); its return value, awaited if a Promise, is the reply. A throw or rejection
 * becomes the command's error. One handler per name: register at a module's top level.
 *
 * @param {string} name snake_case
 * @param {(...args: any[]) => unknown} fn may be async or a generator
 */
export function on(name, fn) {
    if (typeof fn !== 'function') throw new Error('ipc.on: a handler function');
    const owner = current_owner();
    const id = callback((_kind, { request, args }) => answer(owner, fn, request, args));
    let handle;
    try {
        handle = host.ipc_on(name, id);
    } catch (e) {
        forget(id);
        throw e;
    }
    owner.on_cleanup(() => {
        host.free(handle);
        forget(id);
    });
}

/**
 * Runs the handler and sends the host its answer.
 *
 * @param {import('./owner.js').Owner} owner
 * @param {Function} fn
 * @param {number} request
 * @param {unknown[]} args
 */
function answer(owner, fn, request, args) {
    let result;
    try {
        result = owner.run(() => fn(...args));
        if (is_generator(result)) result = run_task(result, owner);
    } catch (e) {
        fail(request, e);
        return;
    }
    Promise.resolve(result).then(
        (value) => {
            try {
                host.ipc_reply(request, true, value ?? null);
            } catch {
                fail(request, new Error('the handler returned something that is not plain data'));
            }
        },
        (e) => fail(request, e),
    );
}

/**
 * @param {number} request
 * @param {unknown} e
 */
function fail(request, e) {
    host.ipc_reply(request, false, e instanceof Error ? e.message : String(e));
}
