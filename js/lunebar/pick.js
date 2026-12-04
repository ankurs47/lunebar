// `pick` (api.md, "Reducing large results"): a jq program that reduces a large JSON payload on the
// thread pool. The I/O wrappers (`bar.http`, `bar.exec`, `bar.watch.file`, `bus.objects`) pass the
// program to Vala, which runs it in the same pool job as the I/O; `pick_error` turns a failure into
// the error config code sees, and `reduce` serves payloads that are already in hand.
import GLib from 'gi://GLib';
import Lunebar from 'gi://Lunebar';
import { abortable } from './abortable.js';

const BUILT_IN = 'resource:///dev/lunebar/';

/**
 * `json` reduced by `program`, parsed. Rejects as `pick_error` describes.
 *
 * @param {string} program a jq program
 * @param {GLib.Bytes | string} json
 * @returns {Promise<unknown>}
 */
export function reduce(program, json) {
    const site = new Error();
    const bytes = typeof json === 'string' ? new GLib.Bytes(new TextEncoder().encode(json)) : json;
    return abortable((cancellable) => Lunebar.Pick.reduce(program, bytes, cancellable)).then(
        (text) => JSON.parse(text),
        (e) => {
            throw pick_error(e, site);
        },
    );
}

/**
 * The error a failed `pick` rejects with: a `PickError` carrying jq's message, placed at the first
 * frame of `site` (an `Error` made when the call started) outside Lunebar's own JS, so a program
 * that doesn't compile is reported at the config line that passed it. Other errors pass through.
 *
 * @param {unknown} e
 * @param {Error} site
 * @returns {unknown}
 */
export function pick_error(e, site) {
    if (!(e instanceof Lunebar.PickError)) return e;
    const error = new Error(`pick: ${e.message}`);
    error.name = 'PickError';
    const frames = (site.stack ?? '')
        .split('\n')
        .filter((frame) => frame && !frame.includes(BUILT_IN));
    error.stack = frames.join('\n');
    const at = /@(.*):(\d+):\d+$/.exec(frames[0] ?? '');
    if (at) {
        error.fileName = at[1];
        error.lineNumber = Number(at[2]);
    }
    return error;
}
