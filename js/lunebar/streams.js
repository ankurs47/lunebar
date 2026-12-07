// Streams (api.md, "Processes, sockets and files"): `bar.socket` and `bar.process`. The host reads
// the input and splits it into lines, so JS gets each read's lines at once; the handlers get them
// one by one. A socket reconnects with backoff, a process restarts with backoff when asked to; both
// end with their owner. Messages are callbacks, not signals: a signal would drop all but the last
// of several messages in one flush.
import { abortable } from './abortable.js';
import { callback, forget, host, host_error } from './host.js';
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

/** One open stream: a handle, and the callback its lines and end arrive on. */
export class HostStream {
    /** @type {((text: string) => void) | null} complete lines, joined by `\n` */
    on_lines = null;
    /** @type {((text: string) => void) | null} one WebSocket message, whole */
    on_message = null;
    /** @type {((error: string | null) => void) | null} */
    on_ended = null;
    /** The exit status of a child, or 128 + the signal; -1 while running or for a socket. */
    status = -1;
    /** The stream's handle; 0 until open. */
    id = 0;
    /** @type {((id: number) => void) | null} */
    #opened = null;
    /** @type {((e: Error) => void) | null} */
    #failed = null;

    constructor() {
        this.callback = callback((kind, payload) => this.#event(kind, payload));
    }

    /**
     * @param {string} kind
     * @param {any} payload
     */
    #event(kind, payload) {
        if (kind === 'ok') this.#opened?.(payload.open);
        else if (kind === 'err') {
            forget(this.callback);
            this.#failed?.(host_error(payload));
        } else if (kind === 'lines') this.on_lines?.(payload);
        else if (kind === 'message') this.on_message?.(payload);
        else if (kind === 'ended') {
            forget(this.callback);
            this.status = payload.status ?? -1;
            this.on_ended?.(payload.error);
        }
    }

    /**
     * A connection to the Unix socket at `path`.
     *
     * @param {string} path
     * @param {number} token
     * @returns {Promise<HostStream>}
     */
    static connect(path, token) {
        return HostStream.#opening((stream) => host.socket(path, token, stream.callback));
    }

    /**
     * A WebSocket connection to `url`; its messages arrive whole on `on_message`.
     *
     * @param {string} url
     * @param {Record<string, string>} headers
     * @param {string[]} protocols
     * @param {number} token
     * @returns {Promise<HostStream>}
     */
    static websocket(url, headers, protocols, token) {
        return HostStream.#opening((stream) =>
            host.websocket(url, headers, protocols, token, stream.callback),
        );
    }

    /**
     * A stream that `start` asks the host to open; resolves once it's open.
     *
     * @param {(stream: HostStream) => void} start
     * @returns {Promise<HostStream>}
     */
    static #opening(start) {
        const stream = new HostStream();
        return new Promise((resolve, reject) => {
            stream.#opened = (id) => {
                stream.id = id;
                resolve(stream);
            };
            stream.#failed = reject;
            start(stream);
        });
    }

    /**
     * Starts `argv` (no shell) with `env` added to the bar's environment.
     *
     * @param {string[]} argv
     * @param {Record<string, string>} env
     */
    static spawn(argv, env) {
        const stream = new HostStream();
        try {
            stream.id = host.spawn(argv, env, stream.callback);
        } catch (e) {
            forget(stream.callback);
            throw e;
        }
        return stream;
    }

    /** @param {string} text written as it is, after what was written before */
    write(text) {
        host.write(this.id, text);
    }

    /** Stops reading and closes it; a child gets SIGTERM. `on_ended` isn't called. */
    close() {
        forget(this.callback);
        host.free(this.id);
    }
}

/**
 * @typedef {object} Session the hooks of one stream user
 * @property {(token: number) => Promise<HostStream>} open
 * @property {(stream: HostStream, owner: Owner) => void} up a stream opened; `owner` lasts while
 *   it does
 * @property {(line: string, owner: Owner) => void} line a line, or a whole WebSocket message
 * @property {(stream: HostStream, error: string | null) => void} down it ended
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
export function keep_open(owner, session) {
    run_task(sessions(owner, session), owner).catch((e) => report(e, session.what));
}

/**
 * @param {Owner} owner
 * @param {Session} session
 * @returns {Generator<Promise<any>, void, any>}
 */
function* sessions(owner, session) {
    let failures = 0;
    for (;;) {
        const opened_at = Date.now();
        try {
            const stream = yield abortable((token) => session.open(token), owner);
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
 * @param {HostStream} stream
 * @param {Owner} owner
 * @param {Session} session
 * @returns {Promise<void>}
 */
function until_ended(stream, owner, session) {
    const live = new Owner(owner);
    return new Promise((resolve) => {
        stream.on_lines = (text) => {
            for (const line of text.split('\n')) session.line(line, live);
        };
        stream.on_message = (text) => session.line(text, live);
        stream.on_ended = (error) => {
            stop_closing();
            live.dispose();
            session.down(stream, error);
            resolve();
        };
        const stop_closing = live.on_cleanup(() => stream.close());
        session.up(stream, live);
    });
}

/**
 * What `bar.socket` returns, and its callbacks get last.
 *
 * @typedef {object} Socket
 * @property {State} connected
 * @property {(msg: unknown) => void} send an object is sent as JSON; a newline is added
 * @property {() => void} close
 */

/**
 * What `bar.process` returns, and its callbacks get last.
 *
 * @typedef {object} Process
 * @property {State} running
 * @property {(text: string) => void} write to its stdin, as it is
 * @property {() => void} kill
 */

/**
 * `bar.socket(path, { framing, on_open, on_message, on_close })`: a Unix socket client that
 * reconnects with backoff. `framing: 'json'` parses each line as JSON.
 *
 * @param {string} path
 * @param {{ framing?: 'lines' | 'json', on_open?: (sock: Socket) => unknown,
 *   on_message?: (msg: any, sock: Socket) => unknown, on_close?: (sock: Socket) => unknown }}
 *   [opts] the callbacks may be generators
 * @returns {Socket}
 */
export function socket(path, { framing = 'lines', on_open, on_message, on_close } = {}) {
    const parse = framing_of(framing, 'socket');
    const owner = new Owner(current_owner());
    const connected = new State(false);
    /** @type {HostStream | null} */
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
        open: (token) => HostStream.connect(path, token),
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
 * `bar.spawn(cmd)`: starts a program detached from the bar, such as an app launched from a click.
 * Never waited on and not stopped with its owner; its output is dropped.
 *
 * @param {string[]} cmd no shell: `['sh', '-c', '...']` when one is wanted
 */
export function spawn(cmd) {
    if (!Array.isArray(cmd) || cmd.length === 0 || !cmd.every((a) => typeof a === 'string')) {
        throw new TypeError("bar.spawn: the command as a list of strings, such as ['foot']");
    }
    host.spawn_detached(cmd);
}

/**
 * `bar.process(cmd, { env, framing, on_line, on_exit, restart })`: a long-running child whose
 * stdout arrives line by line; killed (SIGTERM) with its owner. `restart: true` starts it again
 * with backoff when it exits.
 *
 * @param {string[]} cmd no shell: `['sh', '-c', '...']` when one is wanted
 * @param {{ env?: Record<string, string>, framing?: 'lines' | 'json',
 *   on_line?: (line: any, p: Process) => unknown, on_exit?: (status: number, p: Process) => unknown,
 *   restart?: boolean }} [opts] the callbacks may be generators; `on_exit` gets the exit status
 *   (128 + the signal when killed by one)
 * @returns {Process}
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
    /** @type {HostStream | null} */
    let child = null;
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
        open: async () => HostStream.spawn(cmd, env),
        up: (c) => {
            child = c;
            running.set(true);
        },
        line: (line, live) => deliver(parse, line, live, on_line, handle, 'on_line'),
        down: (c, error) => {
            child = null;
            running.set(false);
            if (error) report(new Error(error), `process ${cmd[0]}`);
            if (on_exit) call(owner, 'on_exit', on_exit, c.status, handle);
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
