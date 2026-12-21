// `bar.read` (api.md, "Processes, sockets and files"): a file's contents once, read on the thread
// pool, in the formats `bar.watch.file` takes. For `/proc` and `/sys`, which never signal a change.

import { request } from '../core/host.js';
import { info, resolve } from '../core/paths.js';
import { current_owner } from '../reactive/owner.js';
import { argument, argument_error, check_options } from '../validate/arguments.js';
import { one_of, string } from '../validate/checks.js';
import { pick_error } from './pick.js';

const OPTIONS = { format: one_of('text', 'lines', 'json'), pick: string };

/**
 * `bar.read(path, { format, pick })`: `null` when the file doesn't exist.
 *
 * @param {string} path absolute, `~/...`, or relative to the config folder
 * @param {{ format?: 'text' | 'lines' | 'json', pick?: string }} [opts] `pick` (a jq program)
 *   needs `format: 'json'`
 * @returns {Promise<unknown>}
 */
export function read(path, opts = {}) {
    const { full, format, pick } = file_options('bar.read', path, opts);
    const site = new Error();
    return request(current_owner(), 'read_file', full, pick ?? null).then(
        (text) => (text === null ? null : parse_contents(format, text)),
        (e) => {
            throw pick_error(e, site);
        },
    );
}

/**
 * The path, resolved, and the options of a call to `api`: `bar.read` or `bar.watch.file`.
 *
 * @param {string} api
 * @param {string} path
 * @param {unknown} opts
 */
export function file_options(api, path, opts) {
    argument(api, string, path, 'the path');
    const { format = 'text', pick } = check_options(api, OPTIONS, opts);
    if (pick !== undefined && format !== 'json') {
        throw argument_error(api, "pick needs format: 'json'");
    }
    return { full: resolve(info.config_dir, path), format, pick };
}

/**
 * A file's text in `format`.
 *
 * @param {string} format
 * @param {string} text
 */
export function parse_contents(format, text) {
    if (format === 'json') return JSON.parse(text);
    if (format !== 'lines') return text;
    const body = text.endsWith('\n') ? text.slice(0, -1) : text;
    return body === '' ? [] : body.split('\n');
}
