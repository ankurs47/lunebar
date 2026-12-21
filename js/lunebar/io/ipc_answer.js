// Answers one `lunebar msg` request that the host delivered to JS (ipc.md): runs the function
// under its owner and sends the host what it returns, awaited, or why it failed.
import { host } from '../core/host.js';
import { message_of } from '../core/report.js';
import { invoke } from '../reactive/task.js';

/**
 * Runs `fn(...args)` and sends the host its answer for `request`.
 *
 * @param {import('../reactive/owner.js').Owner} owner
 * @param {Function} fn may be async or a generator
 * @param {number} request
 * @param {unknown[]} args
 */
export function answer(owner, fn, request, args) {
    invoke(owner, fn, args).then(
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
    host.ipc_reply(request, false, message_of(e));
}
