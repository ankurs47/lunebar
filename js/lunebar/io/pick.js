// `pick` (api.md, "Reducing large results"): a jq program that reduces a large JSON payload on the
// thread pool. The I/O wrappers (`bar.http`, `bar.exec`, `bar.watch.file`, `bus.objects`) pass the
// program to the host, which runs it in the same pool job as the I/O; `pick_error` places a failure
// at the user's line, and `reduce` serves payloads that are already in hand.
import { PickError, parse_json, request } from '../core/host.js';
import { LAYER, user_frame } from '../core/report.js';
import { current_owner } from '../reactive/owner.js';

/**
 * `json` reduced by `program`, parsed. Rejects as `pick_error` describes.
 *
 * @param {string} program a jq program
 * @param {string} json
 * @param {{ owner?: import('../reactive/owner.js').Owner, site?: Error }} [opts] for a caller that waited
 *   before reducing: the owner the call belongs to, and an Error made where it started
 * @returns {Promise<unknown>}
 */
export function reduce(program, json, { owner = current_owner(), site = new Error() } = {}) {
    return request(owner, 'pick', program, json).then(
        (text) => parse_json(text),
        (e) => {
            throw pick_error(e, site);
        },
    );
}

/**
 * The error a failed `pick` rejects with: a `PickError` with `pick: ` and jq's message, placed at
 * the first frame of `site` (an `Error` made when the call started) outside Lunebar's own JS, so a
 * program that doesn't compile is reported at the config line that passed it. Other errors pass
 * through.
 *
 * @param {unknown} e
 * @param {Error} site
 * @returns {unknown}
 */
export function pick_error(e, site) {
    if (!(e instanceof PickError)) return e;
    const error = new PickError(`pick: ${e.message}`);
    const at = user_frame(site.stack);
    error.stack = (site.stack ?? '')
        .split('\n')
        .filter((line) => line.trim() && !line.includes(LAYER))
        .join('\n');
    if (at) Object.assign(error, { fileName: at.file, lineNumber: at.line });
    return error;
}

/**
 * Whether `e` is a `pick` whose program produced nothing (jq's `empty`), which a subscription takes
 * as "not this message".
 *
 * @param {unknown} e
 */
export function is_empty_pick(e) {
    return e instanceof PickError && e.message.startsWith('pick: the program produced no output;');
}
