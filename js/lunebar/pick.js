// `pick` (api.md, "Reducing large results"): a jq program that reduces a large JSON payload on the
// thread pool. The I/O wrappers (`bar.http`, `bar.exec`, `bar.watch.file`, `bus.objects`) pass the
// program to the host, which runs it in the same pool job as the I/O; `pick_error` places a failure
// at the user's line, and `reduce` serves payloads that are already in hand.
import { abortable } from './abortable.js';
import { call } from './host.js';
import { frames } from './report.js';

const BUILT_IN = 'lunebar:/';

/**
 * `json` reduced by `program`, parsed. Rejects as `pick_error` describes.
 *
 * @param {string} program a jq program
 * @param {string} json
 * @returns {Promise<unknown>}
 */
export function reduce(program, json) {
    const site = new Error();
    return abortable((token) => call('pick', program, json, token)).then(
        (text) => JSON.parse(text),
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
    if (!(e instanceof Error) || e.name !== 'PickError') return e;
    const error = new Error(`pick: ${e.message}`);
    error.name = 'PickError';
    const user = frames(site.stack).filter((f) => !f.file.startsWith(BUILT_IN));
    const at = user[0];
    error.stack = (site.stack ?? '')
        .split('\n')
        .filter((line) => line.trim() && !line.includes(BUILT_IN))
        .join('\n');
    if (at) Object.assign(error, { fileName: at.file, lineNumber: at.line });
    return error;
}
