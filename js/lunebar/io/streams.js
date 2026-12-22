// Streams (api.md, "Processes, sockets and files"): `bar.socket` and `bar.process`. The host reads
// the input and splits it into lines, so JS gets each read's lines at once; the handlers get them
// one by one. A socket reconnects with backoff, a process restarts with backoff when asked to; both
// end with their owner. Messages are callbacks, not signals: a signal would drop all but the last
// of several messages in one flush.

import { HostHandle, host, open, subscribe } from '../core/host.js';
import { is_abort, report } from '../core/report.js';
import { current_owner, Owner } from '../reactive/owner.js';
import { State } from '../reactive/signal.js';
import { call, run_task } from '../reactive/task.js';
import { sleep } from '../reactive/time.js';
import { argument, check_options } from '../validate/arguments.js';
import { boolean, callback, command, one_of, string, string_record } from '../validate/checks.js';

const FRAMING = one_of('lines', 'json');
const SOCKET_OPTIONS = {
    framing: FRAMING,
    on_open: callback,
    on_message: callback,
    on_close: callback,
};
const PROCESS_OPTIONS = {
    env: string_record,
    framing: FRAMING,
    on_message: callback,
    on_exit: callback,
    restart: boolean,
};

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

/** One open stream: its handle, and what to do with the lines and the end it reports. */
export class HostStream {
    /** @type {((text: string) => void) | null} complete lines, joined by `\n` */
    on_lines = null;
    /** @type {((text: string, id: number | string | null) => void) | null} one message, whole */
    on_message = null;
    /** @type {((error: string | null) => void) | null} */
    on_ended = null;
    /** The exit status of a child, or 128 + the signal; -1 while running or for a socket. */
    status = -1;
    /** The last 4 KB of a child's stderr once it ended; `''` before, or for a socket. */
    stderr = '';
    /** @type {HostHandle | null} null until open */
    handle = null;

    /**
     * @param {import('../generated/host_functions.js').StreamEvent
     *   | Exclude<import('../generated/host_functions.js').WebSocketEvent, ['ready', null] | ['err', any]>} event
     */
    event([kind, payload]) {
        if (kind === 'lines') this.on_lines?.(payload);
        else if (kind === 'message') this.on_message?.(payload.text, payload.id);
        else {
            if ('status' in payload) {
                this.status = payload.status ?? -1;
                this.stderr = payload.stderr;
            }
            this.on_ended?.(payload.error);
        }
    }

    /**
     * A connection to the Unix socket at `path`, closed with `owner`.
     *
     * @param {string} path
     * @param {Owner} owner
     * @returns {Promise<HostStream>}
     */
    static connect(path, owner) {
        return HostStream.#open(owner, 'socket', [path]);
    }

    /**
     * A WebSocket connection to `url`, closed with `owner`; its messages arrive whole on
     * `on_message`.
     *
     * @param {string} url
     * @param {Record<string, string>} headers
     * @param {string[]} protocols
     * @param {number} max_message_bytes
     * @param {string} request_id the field of a message that has its request id
     * @param {Owner} owner
     * @returns {Promise<HostStream>}
     */
    static websocket(url, headers, protocols, max_message_bytes, request_id, owner) {
        return HostStream.#open(owner, 'websocket', [
            url,
            headers,
            protocols,
            max_message_bytes,
            request_id,
        ]);
    }

    /**
     * @template {'socket' | 'websocket'} N
     * @param {Owner} owner
     * @param {N} name the host's stream
     * @param {import('../generated/host_functions.js').Subscriptions[N]['args']} args
     * @returns {Promise<HostStream>}
     */
    static #open(owner, name, args) {
        const stream = new HostStream();
        return open(owner, name, args, (...event) => stream.event(event)).then((handle) => {
            stream.handle = handle;
            return stream;
        });
    }

    /**
     * Starts `argv` (no shell) with `env` added to the bar's environment; killed with `owner`.
     * With `input`, `write` reaches its stdin; without, its stdin is empty, so a program that
     * reads it (slurp, cat) doesn't wait on a pipe nothing writes to.
     *
     * @param {string[]} argv
     * @param {Record<string, string>} env
     * @param {Owner} owner
     * @param {{ input: boolean }} opts
     */
    static spawn(argv, env, owner, { input }) {
        const stream = new HostStream();
        stream.handle = subscribe(owner, 'spawn', [argv, env, input], (...event) =>
            stream.event(event),
        );
        return stream;
    }

    /** @param {string} text written as it is, after what was written before */
    write(text) {
        host.write(this.handle?.id ?? 0, text);
    }

    /** Stops reading and closes it; a child gets SIGTERM. `on_ended` isn't called. */
    close() {
        this.handle?.close();
    }
}

/**
 * @typedef {object} Hooks what a stream user does with its streams
 * @property {(owner: Owner) => Promise<HostStream>} open a stream that closes with `owner`
 * @property {(stream: HostStream, owner: Owner) => void} up a stream opened; `owner` lasts while
 *   it does
 * @property {(line: string, owner: Owner, id?: number | string | null) => void} line a line, or a
 *   whole WebSocket message and the request id found in it
 * @property {(stream: HostStream, error: string | null) => void} down it ended
 * @property {() => boolean} again whether to open another after it ends or fails to open
 * @property {string} what for the log
 */

/**
 * A stream user that keeps a stream open (`bar.socket`, `bar.process`, `bar.ws`): its owner, which
 * closes it, a flag that's true while a stream is up, and that stream.
 */
export class Session {
    owner = new Owner(current_owner());
    up = new State(false);
    /** @type {HostStream | null} */
    stream = null;

    /** @param {string} what for the log and errors: `'socket /run/x.sock'` */
    constructor(what) {
        this.what = what;
        this.owner.on_cleanup(() => this.up.set(false));
    }

    /**
     * Opens streams one after another as `hooks` say, keeping `up` and `stream` current, until
     * `again()` is false or the session is closed. A failure to open is logged once per run of
     * failures.
     *
     * @param {Omit<Hooks, 'what' | 'up' | 'down'> & Partial<Pick<Hooks, 'up' | 'down'>>} hooks
     */
    keep_open({ up, down, ...rest }) {
        /** @type {Hooks} */
        const hooks = {
            ...rest,
            what: this.what,
            up: (stream, live) => {
                this.stream = stream;
                this.up.set(true);
                up?.(stream, live);
            },
            down: (stream, error) => {
                this.stream = null;
                this.up.set(false);
                down?.(stream, error);
            },
        };
        run_task(sessions(this.owner, hooks), this.owner).catch((e) => report(e, this.what));
    }

    /**
     * The stream that's up; throws `what: not_up` while none is.
     *
     * @param {string} not_up `'not connected'`
     */
    current(not_up) {
        if (!this.stream) throw new Error(`${this.what}: ${not_up}`);
        return this.stream;
    }

    close() {
        this.owner.dispose();
    }
}

/**
 * @param {Owner} owner
 * @param {Hooks} session
 * @returns {Generator<Promise<any>, void, any>}
 */
function* sessions(owner, session) {
    let failures = 0;
    for (;;) {
        const opened_at = Date.now();
        try {
            const stream = yield session.open(owner);
            yield until_ended(stream, owner, session);
            if ((Date.now() - opened_at) / 1000 >= STABLE_S) failures = 0;
        } catch (e) {
            if (is_abort(e)) throw e;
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
 * @param {Hooks} session
 * @returns {Promise<void>}
 */
function until_ended(stream, owner, session) {
    const live = new Owner(owner);
    return new Promise((resolve) => {
        stream.on_lines = (text) => {
            for (const line of text.split('\n')) session.line(line, live);
        };
        stream.on_message = (text, id) => session.line(text, live, id);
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
 * @property {() => void} close kills it (SIGTERM) and stops any restart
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
export function socket(path, opts = {}) {
    argument('bar.socket', string, path, 'the path');
    const given = check_options('bar.socket', SOCKET_OPTIONS, opts);
    const { framing = 'lines', on_open, on_message, on_close } = given;
    const parse = framing_of(framing);
    const session = new Session(`socket ${path}`);
    const handle = {
        connected: session.up,
        /** @param {unknown} msg an object is sent as JSON; a newline is added */
        send(msg) {
            session.current('not connected').write(as_line(msg));
        },
        close: () => session.close(),
    };
    session.keep_open({
        open: (owner) => HostStream.connect(path, owner),
        up: (_, live) => {
            if (on_open) call(live, 'on_open', on_open, handle);
        },
        line: (line, live) => deliver(parse, line, live, on_message, handle, 'on_message'),
        down: () => {
            if (on_close) call(session.owner, 'on_close', on_close, handle);
        },
        again: () => true,
    });
    return handle;
}

/**
 * `bar.spawn(cmd)`: starts a program detached from the bar, such as an app launched from a click.
 * Never waited on and not stopped with its owner; its output is dropped.
 *
 * @param {string[]} cmd no shell: `['sh', '-c', '...']` when one is wanted
 */
export function spawn(cmd) {
    argument('bar.spawn', command, cmd);
    host.spawn_detached(cmd);
}

/**
 * `bar.process(cmd, { env, framing, on_message, on_exit, restart })`: a long-running child whose
 * stdout arrives line by line; killed (SIGTERM) by `close()` or with its owner. `restart: true`
 * starts it again with backoff when it exits.
 *
 * @param {string[]} cmd no shell: `['sh', '-c', '...']` when one is wanted
 * @param {{ env?: Record<string, string>, framing?: 'lines' | 'json',
 *   on_message?: (msg: any, p: Process) => unknown,
 *   on_exit?: (status: number, p: Process) => unknown,
 *   restart?: boolean }} [opts] the callbacks may be generators; `on_exit` gets the exit status
 *   (128 + the signal when killed by one)
 * @returns {Process}
 */
export function process(cmd, opts = {}) {
    argument('bar.process', command, cmd);
    const given = check_options('bar.process', PROCESS_OPTIONS, opts);
    const { env = {}, framing = 'lines', on_message, on_exit, restart = false } = given;
    const parse = framing_of(framing);
    const session = new Session(`process ${cmd[0]}`);
    const handle = {
        running: session.up,
        /** @param {string} text written to its stdin as it is */
        write(text) {
            session.current('not running').write(text);
        },
        close: () => session.close(),
    };
    session.keep_open({
        open: async (owner) => HostStream.spawn(cmd, env, owner, { input: true }),
        line: (line, live) => deliver(parse, line, live, on_message, handle, 'on_message'),
        down: (c, error) => {
            if (error) report(new Error(error), session.what);
            if (on_exit) call(session.owner, 'on_exit', on_exit, c.status, handle);
        },
        again: () => restart,
    });
    return handle;
}

/**
 * The line parser for `framing`, already checked.
 *
 * @param {string} framing
 * @returns {(line: string) => unknown}
 */
function framing_of(framing) {
    return framing === 'json' ? (line) => JSON.parse(line) : (line) => line;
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
