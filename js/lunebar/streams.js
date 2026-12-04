// Streams (api.md, "Processes, sockets and files"): `bar.socket` and `bar.process`. Vala reads the
// input and splits it into lines (Lunebar.LineStream), so JS gets each read's lines at once; the
// handlers get them one by one. A socket reconnects with backoff, a process restarts with backoff
// when asked to; both end with their owner. Messages are callbacks, not signals: a signal would
// drop all but the last of several messages in one flush.
import Lunebar from 'gi://Lunebar';
import { abortable } from './abortable.js';
import { current_owner, Owner } from './owner.js';
import { report } from './report.js';
import { State } from './signal.js';
import { call, run_task } from './task.js';
import { sleep } from './time.js';

// Backoff between attempts: doubling from the first, up to the last; a connection that stayed up
// this long starts again from the first.
const FIRST_DELAY_S = 0.5;
const MAX_DELAY_S = 30;
const STABLE_S = 10;

/**
 * Seconds to wait before attempt `n` (from 0) after a failure.
 *
 * @param {number} n
 */
export function backoff(n) {
    return Math.min(MAX_DELAY_S, FIRST_DELAY_S * 2 ** n);
}

/**
 * @typedef {object} Session the hooks of one stream user
 * @property {(cancellable: any) => Promise<Lunebar.LineStream>} open
 * @property {(stream: Lunebar.LineStream, owner: Owner) => void} up a stream opened; `owner`
 *   lasts while it does
 * @property {(line: string, owner: Owner) => void} line
 * @property {(stream: Lunebar.LineStream, error: string | null) => void} down it ended
 * @property {() => boolean} again whether to open another after it ends or fails to open
 * @property {string} what for the log
 */

/**
 * Opens streams one after another under `owner`, as `session` says, until `again()` is false or
 * the owner is disposed. A failure to open is logged once per run of failures.
 *
 * @param {Owner} owner
 * @param {Session} session
 */
function keep_open(owner, session) {
    run_task(sessions(owner, session), owner).catch((e) => report(e, session.what));
}

/**
 * @param {Owner} owner
 * @param {Session} session
 */
function* sessions(owner, session) {
    let failures = 0;
    for (;;) {
        const opened_at = Date.now();
        try {
            const stream = yield abortable((c) => session.open(c), owner);
            yield until_ended(stream, owner, session);
            if ((Date.now() - opened_at) / 1000 >= STABLE_S) failures = 0;
        } catch (e) {
            if (e instanceof Error && e.name === 'AbortError') throw e;
            if (failures === 0) report(e, session.what);
        }
        if (!session.again()) return;
        yield sleep(backoff(failures++));
    }
}

/**
 * Feeds `stream` to `session` until it ends; resolves then. Its lines' handlers run under an
 * owner that lasts as long as the stream.
 *
 * @param {Lunebar.LineStream} stream
 * @param {Owner} owner
 * @param {Session} session
 * @returns {Promise<void>}
 */
function until_ended(stream, owner, session) {
    const live = new Owner(owner);
    return new Promise((resolve) => {
        const lines_id = stream.connect('lines', (_, text) => {
            for (const line of text.split('\n')) session.line(line, live);
        });
        const end = (/** @type {string | null} */ error) => {
            stream.disconnect(lines_id);
            stream.disconnect(ended_id);
            forget();
            live.dispose();
            session.down(stream, error);
            resolve();
        };
        const ended_id = stream.connect('ended', (_, error) => end(error));
        const forget = live.on_cleanup(() => {
            stream.disconnect(lines_id);
            stream.disconnect(ended_id);
            stream.close();
        });
        session.up(stream, live);
    });
}

/**
 * `bar.socket(path, { framing, on_open, on_message, on_close })`: a Unix socket client that
 * reconnects with backoff. `framing: 'json'` parses each line as JSON.
 *
 * @param {string} path
 * @param {{ framing?: 'lines' | 'json', on_open?: Function, on_message?: Function,
 *   on_close?: Function }} [opts] the callbacks get the socket last, and may be generators
 */
export function socket(path, { framing = 'lines', on_open, on_message, on_close } = {}) {
    const parse = framing_of(framing, 'socket');
    const owner = new Owner(current_owner());
    const connected = new State(false);
    /** @type {Lunebar.LineStream | null} */
    let stream = null;
    const handle = {
        connected,
        /** @param {unknown} msg an object is sent as JSON; a newline is added */
        send(msg) {
            if (!stream) throw new Error(`socket ${path}: not connected`);
            stream.write(as_line(msg));
        },
        close: () => owner.dispose(),
    };
    keep_open(owner, {
        what: `socket ${path}`,
        open: (c) => Lunebar.LineStream.open_socket(path, c),
        up: (s, live) => {
            stream = s;
            connected.set(true);
            if (on_open) call(live, 'on_open', on_open, handle);
        },
        line: (line, live) => deliver(parse, line, live, on_message, handle, 'on_message'),
        down: () => {
            stream = null;
            connected.set(false);
            if (on_close) call(owner, 'on_close', on_close, handle);
        },
        again: () => true,
    });
    owner.on_cleanup(() => connected.set(false));
    return handle;
}

/**
 * `bar.process(cmd, { env, framing, on_line, on_exit, restart })`: a long-running child whose
 * stdout arrives line by line; killed (SIGTERM) with its owner. `restart: true` starts it again
 * with backoff when it exits.
 *
 * @param {string[]} cmd no shell: `['sh', '-c', '...']` when one is wanted
 * @param {{ env?: Record<string, string>, framing?: 'lines' | 'json', on_line?: Function,
 *   on_exit?: Function, restart?: boolean }} [opts] the callbacks get the process last, and may be
 *   generators; `on_exit` gets the exit status first (128 + the signal when killed by one)
 */
export function process(
    cmd,
    { env = {}, framing = 'lines', on_line, on_exit, restart = false } = {},
) {
    if (!Array.isArray(cmd) || cmd.length === 0) {
        throw new Error(
            "process: cmd is an array, such as ['swaync-client', '--subscribe-waybar']",
        );
    }
    const parse = framing_of(framing, 'process');
    const owner = new Owner(current_owner());
    const running = new State(false);
    /** @type {Lunebar.Child | null} */
    let child = null;
    const pairs = Object.entries(env).map(([name, value]) => `${name}=${value}`);
    const handle = {
        running,
        /** @param {string} text written to its stdin as it is */
        write(text) {
            if (!child) throw new Error(`process ${cmd[0]}: not running`);
            child.write(text);
        },
        kill: () => owner.dispose(),
    };
    keep_open(owner, {
        what: `process ${cmd[0]}`,
        open: async () => Lunebar.Child.spawn(cmd, pairs),
        up: (c) => {
            child = /** @type {Lunebar.Child} */ (c);
            running.set(true);
        },
        line: (line, live) => deliver(parse, line, live, on_line, handle, 'on_line'),
        down: (c, error) => {
            child = null;
            running.set(false);
            if (error) report(new Error(error), `process ${cmd[0]}`);
            const status = /** @type {Lunebar.Child} */ (c).status;
            if (on_exit) call(owner, 'on_exit', on_exit, status, handle);
        },
        again: () => restart,
    });
    owner.on_cleanup(() => running.set(false));
    return handle;
}

/**
 * The line parser for `framing`.
 *
 * @param {string} framing
 * @param {string} api
 * @returns {(line: string) => unknown}
 */
function framing_of(framing, api) {
    if (framing === 'lines') return (line) => line;
    if (framing === 'json') return (line) => JSON.parse(line);
    throw new Error(`${api}: framing is 'lines' or 'json'`);
}

/**
 * Calls `fn(message, handle)` under `owner` for one line; a line that doesn't parse is reported.
 *
 * @param {(line: string) => unknown} parse
 * @param {string} line
 * @param {Owner} owner
 * @param {Function | undefined} fn
 * @param {object} handle
 * @param {string} what
 */
function deliver(parse, line, owner, fn, handle, what) {
    if (!fn) return;
    let message;
    try {
        message = parse(line);
    } catch (e) {
        report(e, `${what} (a line that isn't JSON)`);
        return;
    }
    call(owner, what, /** @type {(...a: any[]) => any} */ (fn), message, handle);
}

/** @param {unknown} msg */
function as_line(msg) {
    const text = typeof msg === 'string' ? msg : JSON.stringify(msg);
    return text.endsWith('\n') ? text : `${text}\n`;
}
