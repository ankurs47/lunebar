// `bar.exec` (api.md, "Processes, sockets and files"): runs a command to completion and resolves
// with its output. Built on the stream `bar.process` uses: stdout arrives as lines (a trailing
// `\r` dropped, no final newline); stderr goes to the bar's log, its end kept for the result. Ends
// with its owner, which kills the child.
import { abortable } from './abortable.js';
import { argument, check_options } from './arguments.js';
import { boolean, command, duration, string, string_record } from './checks.js';
import { AbortError } from './host.js';
import { current_owner } from './owner.js';
import { reduce } from './pick.js';
import { HostStream } from './streams.js';
import { seconds, within } from './time.js';

const DEFAULT_TIMEOUT_S = 10;
const JSON_OPTIONS = { env: string_record, timeout: duration, pick: string };
const OPTIONS = { ...JSON_OPTIONS, check: boolean };

/**
 * @typedef {object} ExecResult
 * @property {string} stdout
 * @property {number} status the exit status, or 128 + the signal that ended it; 127 when the
 *   program wasn't found
 * @property {string} stderr its last 4 KB, in whole lines (it's logged too)
 * @property {unknown} [picked] the `pick` program's result
 */

/** A command that exited with a status other than 0, under `check`. */
export class ExecError extends Error {
    /**
     * @param {string[]} cmd
     * @param {ExecResult} result
     */
    constructor(cmd, result) {
        super(`exec ${cmd[0]}: exited with status ${result.status}`);
        this.name = 'ExecError';
        this.result = result;
        /** A short text to show: stderr's last line, else the status. */
        this.reason =
            result.stderr.trimEnd().split('\n').at(-1) || `Exited with status ${result.status}`;
    }
}

/**
 * `bar.exec(cmd, { env, timeout, check, pick })`: `{ stdout, status }`. A status other than 0
 * rejects with an `ExecError` unless `check: false`; `pick` is a jq program run on stdout as JSON,
 * its result in `picked`.
 *
 * @param {string[]} cmd no shell: `['sh', '-c', '...']` when one is wanted
 * @param {{ env?: Record<string, string>, timeout?: number | string, check?: boolean,
 *   pick?: string }} [opts]
 * @returns {Promise<ExecResult>}
 */
export function exec(cmd, opts = {}) {
    argument('bar.exec', command, cmd);
    return completed(cmd, check_options('bar.exec', OPTIONS, opts));
}

/**
 * `bar.exec.json(cmd, { env, timeout, pick })`: stdout parsed as JSON, or `pick`'s result. Rejects
 * as `bar.exec` does with `check`, and when stdout isn't JSON.
 *
 * @param {string[]} cmd
 * @param {{ env?: Record<string, string>, timeout?: number | string, pick?: string }} [opts]
 * @returns {Promise<unknown>}
 */
exec.json = (cmd, opts = {}) => {
    argument('bar.exec.json', command, cmd);
    const given = check_options('bar.exec.json', JSON_OPTIONS, opts);
    return completed(cmd, given).then((r) =>
        given.pick === undefined ? JSON.parse(r.stdout) : r.picked,
    );
};

/**
 * `bar.exec` with checked options.
 *
 * @param {string[]} cmd
 * @param {{ env?: Record<string, string>, timeout?: number | string, check?: boolean,
 *   pick?: string }} given
 * @returns {Promise<ExecResult>}
 */
function completed(cmd, given) {
    const { env = {}, timeout = DEFAULT_TIMEOUT_S, check = true, pick } = given;
    // Taken now: after the first wait, neither the owner nor the caller's line is known.
    const owner = current_owner();
    const site = new Error();
    const limit = seconds(timeout);
    return abortable(() => run(cmd, env, limit, owner), owner).then(async (result) => {
        if (check && result.status !== 0) throw new ExecError(cmd, result);
        if (pick !== undefined) result.picked = await reduce(pick, result.stdout, { owner, site });
        return result;
    });
}

/**
 * Runs `cmd` until it exits, killing it after `limit` seconds or when `owner` goes.
 *
 * @param {string[]} cmd
 * @param {Record<string, string>} env
 * @param {number} limit
 * @param {import('./owner.js').Owner} owner
 * @returns {Promise<ExecResult>}
 */
async function run(cmd, env, limit, owner) {
    const stream = HostStream.spawn(cmd, env, owner, { input: false });
    /** @type {Promise<ExecResult>} */
    const ended = new Promise((resolve, reject) => {
        /** @type {string[]} */
        const batches = [];
        stream.on_lines = (text) => batches.push(text);
        stream.on_ended = (error) => {
            if (error) reject(new Error(`exec ${cmd[0]}: ${error}`));
            else {
                const { status, stderr } = stream;
                resolve({ stdout: batches.join('\n'), status, stderr });
            }
        };
    });
    // A stream closed with its owner never ends, so the owner going ends the wait, and its timer.
    /** @type {() => void} */
    let forget = () => {};
    /** @type {Promise<never>} */
    const gone = new Promise((_, reject) => {
        forget = owner.on_cleanup(() => reject(new AbortError()));
    });
    const late = new Error(`exec ${cmd[0]}: timed out after ${limit} s`);
    try {
        return await within(Promise.race([ended, gone]), limit, late);
    } catch (e) {
        if (e === late) stream.close();
        throw e;
    } finally {
        forget();
    }
}
