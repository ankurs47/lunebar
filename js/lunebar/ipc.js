// `bar.ipc.on(name, fn)` (ipc.md, "Custom commands"): `lunebar msg call <name> [args...]` runs
// `fn(...args)` and prints what it returns. The handler belongs to the owner it was registered in;
// the host waits 10 s for its answer.
import { callback, forget, host } from './host.js';
import { answer } from './ipc_answer.js';
import { current_owner } from './owner.js';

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
