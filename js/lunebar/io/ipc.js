// `bar.ipc.on(name, fn)` (ipc.md, "Custom commands"): `lunebar msg call <name> [args...]` runs
// `fn(...args)` and prints what it returns. The handler belongs to the owner it was registered in;
// the host waits 10 s for its answer.

import { subscribe } from '../core/host.js';
import { current_owner } from '../reactive/owner.js';
import { argument } from '../validate/arguments.js';
import { callback, string } from '../validate/checks.js';
import { answer } from './ipc_answer.js';

/**
 * Registers `fn` for `lunebar msg call <name>`. Its arguments are strings as typed (any JSON value
 * over the raw socket); its return value, awaited if a Promise, is the reply. A throw or rejection
 * becomes the command's error. One handler per name: register at a module's top level.
 *
 * @param {string} name snake_case
 * @param {(...args: any[]) => unknown} fn may be async or a generator
 */
export function on(name, fn) {
    argument('bar.ipc.on', string, name, 'the name');
    argument('bar.ipc.on', callback, fn, 'the handler');
    const owner = current_owner();
    subscribe(owner, 'ipc_on', [name], (_kind, { request, args }) =>
        answer(owner, fn, request, args),
    );
}
