// `bar.ws` (api.md, "Network"): a WebSocket client that reconnects with backoff, as `bar.socket`
// does, and closes with its owner; libsoup pings it. Messages that parse as JSON arrive parsed.
// `request` and `subscribe` tag what they send with an id under `request_id` and take the replies
// that carry it, so a protocol of numbered requests needs no bookkeeping in config code.

import { AbortError } from '../core/host.js';
import { log_config, report } from '../core/report.js';
import { is_plain_object } from '../core/util.js';
import { current_owner } from '../reactive/owner.js';
import { call } from '../reactive/task.js';
import { seconds, within } from '../reactive/time.js';
import { argument, check_options } from '../validate/arguments.js';
import { callback, duration, string, string_record, strings } from '../validate/checks.js';
import { is_empty_pick, reduce } from './pick.js';
import { HostStream, Session } from './streams.js';

const REQUEST_TIMEOUT_S = 10;
/** The largest message taken by default; libsoup's own 128 KiB is too small for a state dump. */
const MAX_MESSAGE_BYTES = 16 * 1024 * 1024;

/** @type {import('../validate/checks.js').Check<number>} */
const positive_integer = (v) =>
    typeof v === 'number' && Number.isInteger(v) && v > 0 && v <= 0xffffffff
        ? null
        : 'a whole number of bytes';

const REQUEST_OPTIONS = { timeout: duration, pick: string };
const OPTIONS = {
    headers: string_record,
    protocols: strings,
    request_id: string,
    max_message_size: positive_integer,
    unsubscribe: callback,
    on_open: callback,
    on_message: callback,
    on_close: callback,
};

/** @type {import('../validate/checks.js').Check} */
const ws_url = (v) =>
    typeof v === 'string' && /^wss?:\/\//i.test(v) ? null : 'a ws:// or wss:// URL';

/**
 * @typedef {import('../reactive/owner.js').Owner} Owner
 * @typedef {import('../reactive/signal.js').State} State
 */

/**
 * @typedef {object} WebSocket What `bar.ws` returns, and its callbacks get last.
 * @property {State} connected
 * @property {(msg: unknown) => void} send an object is sent as JSON
 * @property {(msg: Record<string, unknown>, opts?: { timeout?: number | string, pick?: string }) =>
 *   Promise<any>} request the first reply with its id, reduced by `pick` (a jq program) if given
 * @property {(msg: Record<string, unknown>, fn: (reply: any) => unknown,
 *   opts?: { pick?: string }) => Subscription} subscribe with `pick`, `fn` gets what the
 *   program makes of each message, and none that make nothing; `ready` is the first reply as sent
 * @property {(match: (msg: any) => unknown, opts?: { timeout?: number | string }) =>
 *   Promise<any>} wait the first message `match` accepts, which goes nowhere else
 * @property {() => void} close
 */

/**
 * @typedef {object} Waiter a `wait` for a message
 * @property {(msg: any) => unknown} match
 * @property {(msg: any) => void} resolve
 * @property {(e: Error) => void} reject
 */

/**
 * @typedef {object} Subscription A request sent over a WebSocket: `ready` is its reply and `close`
 *   abandons it.
 * @property {Promise<any>} ready the first reply; rejects with AbortError if closed first
 * @property {() => void} close
 */

/**
 * @typedef {object} Pending a request waiting for its reply
 * @property {(text: string, parsed: Parsed) => void} resolve the reply's text, and it parsed
 * @property {(e: Error) => void} reject
 */

/**
 * @typedef {object} Subscriber
 * @property {Record<string, unknown>} msg as given, without an id
 * @property {(reply: any) => unknown} fn
 * @property {Owner} owner the caller's, which it ends with
 * @property {(parsed: Parsed) => void} first resolves `ready` with the message parsed
 * @property {string | undefined} pick a jq program run on each message before `fn` gets it
 * @property {Error} site where it was subscribed, for a failing `pick`
 * @property {Promise<unknown>} chain the picks so far: they finish in the order they began
 * @property {boolean} closed set by `close`; nothing more goes to `fn`
 */

/**
 * `bar.ws(url, { headers, protocols, request_id, max_message_size, unsubscribe, on_open,
 * on_message, on_close })`.
 *
 * @param {string} url `ws://` or `wss://`
 * @param {{ headers?: Record<string, string>, protocols?: string[], request_id?: string,
 *   max_message_size?: number, unsubscribe?: (id: number) => unknown,
 *   on_open?: (ws: WebSocket) => unknown, on_message?: (msg: any, ws: WebSocket) => unknown,
 *   on_close?: (ws: WebSocket) => unknown }} [opts] the callbacks may be generators;
 *   `max_message_size` is the largest message in bytes (16 MiB); `unsubscribe` gives the message
 *   to send when a subscription with that id closes, which gets a fresh `request_id` of its own
 * @returns {WebSocket}
 */
export function ws(url, opts = {}) {
    argument('bar.ws', ws_url, url, 'the URL');
    const given = check_options('bar.ws', OPTIONS, opts);
    const {
        headers = {},
        protocols = [],
        request_id = 'id',
        max_message_size = MAX_MESSAGE_BYTES,
        unsubscribe,
        on_open,
        on_message,
        on_close,
    } = given;
    return new Connection(url, request_id, unsubscribe).start({
        headers,
        protocols,
        max_message_size,
        on_open,
        on_message,
        on_close,
    });
}

class Connection extends Session {
    /** Whether `on_open` has finished on this connection, so subscriptions may go out. */
    opened = false;
    next_id = 1;
    /** @type {Map<unknown, Pending>} */
    pending = new Map();
    /** @type {Map<unknown, Subscriber>} by the id it was last sent with */
    subscribers = new Map();
    /** @type {Set<Waiter>} */
    waiters = new Set();

    /**
     * @param {string} url
     * @param {string} request_id
     * @param {((id: number) => unknown) | undefined} unsubscribe
     */
    constructor(url, request_id, unsubscribe) {
        super(`ws ${url}`);
        this.url = url;
        this.request_id = request_id;
        this.unsubscribe_message = unsubscribe;
        // A stream closed with the owner never reports its end, so whatever closes the connection
        // (`ws.close()`, or its own owner going) ends the requests still waiting.
        this.owner.on_cleanup(() => this.reject_waiting());
        /** @type {WebSocket} */
        this.handle = {
            connected: this.up,
            send: (msg) => this.send(msg),
            request: (msg, opts = {}) => {
                const { timeout, pick } = check_options('ws.request', REQUEST_OPTIONS, opts);
                return this.request(msg, timeout, pick);
            },
            subscribe: (msg, fn, opts = {}) => {
                const { pick } = check_options('ws.subscribe', { pick: string }, opts);
                return this.subscribe(msg, fn, pick);
            },
            wait: (match, opts = {}) => {
                argument('ws.wait', callback, match, 'the match');
                const { timeout } = check_options('ws.wait', { timeout: duration }, opts);
                return this.wait(match, timeout);
            },
            close: () => this.close(),
        };
    }

    /**
     * Starts connecting; the handle.
     *
     * @param {{ headers: Record<string, string>, protocols: string[], max_message_size: number,
     *   on_open?: Function, on_message?: Function, on_close?: Function }} opts
     */
    start({ headers, protocols, max_message_size, on_open, on_message, on_close }) {
        this.keep_open({
            open: (owner) =>
                HostStream.websocket(
                    this.url,
                    headers,
                    protocols,
                    max_message_size,
                    this.request_id,
                    owner,
                ),
            up: (stream, live) => this.opened_with(stream, live, on_open),
            line: (text, live, id) => this.message(text, live, on_message, id),
            down: (_, error) => this.closed(on_close, error),
            again: () => true,
        });
        return this.handle;
    }

    /**
     * @param {HostStream} stream
     * @param {Owner} live
     * @param {Function | undefined} on_open
     */
    opened_with(stream, live, on_open) {
        const opened = on_open ? call(live, 'on_open', on_open, this.handle) : undefined;
        // After on_open, which may have to authenticate first.
        Promise.resolve(opened)
            .catch(() => {})
            .then(() => {
                if (this.stream !== stream) return;
                this.opened = true;
                this.resubscribe();
            });
    }

    /**
     * @param {Function | undefined} on_close
     * @param {string | null} error why it closed, when it wasn't a normal close
     */
    closed(on_close, error) {
        this.opened = false;
        // Under the connection's owner, so a custom service's `lunebar msg services` lists it.
        if (error && !this.owner.disposed)
            this.owner.run(() => log_config('error', null, 0, `ws ${this.url}: ${error}`));
        this.reject_waiting();
        if (on_close) call(this.owner, 'on_close', on_close, this.handle);
    }

    /** Rejects the requests and waits still waiting for a reply this connection will not give. */
    reject_waiting() {
        for (const { reject } of [...this.pending.values(), ...this.waiters]) {
            reject(new Error(`ws ${this.url}: the connection closed`));
        }
        this.pending.clear();
        this.waiters.clear();
    }

    /**
     * One message: a reply goes to its request or subscriber, anything else to `on_message`. The
     * host found `id` in the text, so it's parsed only for what takes the parsed message: a
     * `wait`, `on_message`, a reply no `pick` reduces.
     *
     * @param {string} text
     * @param {Owner} live
     * @param {Function | undefined} on_message
     * @param {number | string | null | undefined} id
     */
    message(text, live, on_message, id) {
        /** @type {Parsed} */
        const parsed = once_parsed(text);
        if (this.waiters.size > 0 && this.waited(parsed())) return;
        const key = id ?? undefined;
        const waiting = key === undefined ? undefined : this.pending.get(key);
        const subscriber = key === undefined ? undefined : this.subscribers.get(key);
        if (waiting) {
            this.pending.delete(key);
            waiting.resolve(text, parsed);
        } else if (subscriber) {
            subscriber.first(parsed);
            this.deliver(subscriber, parsed, text);
        } else if (on_message) {
            call(live, 'on_message', on_message, parsed(), this.handle);
        }
    }

    /**
     * Gives `subscriber` a message: as it is, or reduced by its `pick`, where a program that
     * produces nothing drops the message.
     *
     * @param {Subscriber} subscriber
     * @param {Parsed} parsed
     * @param {string} text
     */
    deliver(subscriber, parsed, text) {
        const { owner, fn, pick, site } = subscriber;
        if (pick === undefined) return void call(owner, 'a subscription', fn, parsed());
        subscriber.chain = subscriber.chain
            .then(() => (subscriber.closed ? undefined : reduce(pick, text, { owner, site })))
            .then(
                (picked) => {
                    if (!subscriber.closed) call(owner, 'a subscription', fn, picked);
                },
                (e) => {
                    if (subscriber.closed || is_empty_pick(e) || e instanceof AbortError) return;
                    owner.run(() => report(e, 'a subscription'));
                },
            );
    }

    /**
     * Gives `msg` to the first `wait` that accepts it; whether one did.
     *
     * @param {unknown} msg
     */
    waited(msg) {
        for (const waiter of this.waiters) {
            let accepted = false;
            try {
                accepted = Boolean(waiter.match(msg));
            } catch (e) {
                this.owner.run(() => report(e, "a ws.wait's match"));
            }
            if (!accepted) continue;
            this.waiters.delete(waiter);
            waiter.resolve(msg);
            return true;
        }
        return false;
    }

    /**
     * @param {(msg: any) => unknown} match
     * @param {number | string | undefined} timeout
     * @returns {Promise<any>}
     */
    wait(match, timeout) {
        const owner = current_owner();
        if (owner.disposed) return Promise.reject(new AbortError());
        const limit = seconds(timeout ?? REQUEST_TIMEOUT_S);
        /** @type {Waiter | null} */
        let waiter = null;
        const got = new Promise((resolve, reject) => {
            waiter = { match, resolve, reject };
            this.waiters.add(waiter);
        });
        const late = new Error(`ws ${this.url}: no matching message in ${limit} s`);
        return within(got, limit, late, owner).finally(() => {
            if (waiter) this.waiters.delete(waiter);
        });
    }

    /** @param {unknown} msg */
    send(msg) {
        this.current('not connected').write(typeof msg === 'string' ? msg : JSON.stringify(msg));
    }

    /**
     * @param {Record<string, unknown>} msg
     * @param {number | string | undefined} timeout
     * @param {string} [pick] a jq program the reply is reduced by
     * @returns {Promise<any>}
     */
    request(msg, timeout, pick) {
        const owner = current_owner();
        if (owner.disposed) return Promise.reject(new AbortError());
        const site = new Error();
        const id = this.next_id++;
        let limit = 0;
        try {
            limit = seconds(timeout ?? REQUEST_TIMEOUT_S);
            this.send({ ...msg, [this.request_id]: id });
        } catch (e) {
            return Promise.reject(e);
        }
        const reply = new Promise((resolve, reject) =>
            this.pending.set(id, {
                resolve: (text, parsed) =>
                    resolve(pick === undefined ? parsed() : reduce(pick, text, { owner, site })),
                reject,
            }),
        );
        const late = new Error(`ws ${this.url}: no reply in ${limit} s`);
        return within(reply, limit, late, owner).finally(() => this.pending.delete(id));
    }

    /**
     * @param {Record<string, unknown>} msg
     * @param {(reply: any) => unknown} fn
     * @param {string} [pick] a jq program each message is reduced by
     * @returns {Subscription}
     */
    subscribe(msg, fn, pick) {
        const owner = current_owner();
        /** @type {{ resolve: (reply: any) => void, reject: (e: Error) => void } | null} */
        let settle = null;
        /** @type {Promise<any>} */
        const ready = new Promise((resolve, reject) => {
            settle = { resolve, reject };
        });
        // Rejected when closed first; only a caller that awaits it should hear of that.
        ready.catch(() => {});
        /** @param {(s: NonNullable<typeof settle>) => void} fn */
        const once = (fn) => {
            if (settle) fn(settle);
            settle = null;
        };
        /** @type {Subscriber} */
        const subscriber = {
            msg,
            fn,
            owner,
            first: (parsed) => once((s) => s.resolve(parsed())),
            pick,
            site: new Error(),
            chain: Promise.resolve(),
            closed: false,
        };
        let forget_cleanup = () => {};
        const close = () => {
            forget_cleanup();
            subscriber.closed = true;
            once((s) => s.reject(new AbortError()));
            this.forget(subscriber);
        };
        // A disposed owner's cleanup runs at once: closed before it is ever registered.
        forget_cleanup = owner.on_cleanup(close);
        if (owner.disposed) return { ready, close };
        if (this.opened) this.send_subscription(subscriber);
        else this.subscribers.set(Symbol(), subscriber);
        return { ready, close };
    }

    /**
     * Drops `subscriber`, telling the server with the `unsubscribe` option's message when it was
     * sent on the connection that's up.
     *
     * @param {Subscriber} subscriber
     */
    forget(subscriber) {
        for (const [id, s] of this.subscribers) {
            if (s !== subscriber) continue;
            this.subscribers.delete(id);
            if (this.unsubscribe_message && this.opened && typeof id === 'number') {
                this.send_unsubscribe(this.unsubscribe_message, id);
            }
        }
    }

    /**
     * @param {(id: number) => unknown} message
     * @param {number} id
     */
    send_unsubscribe(message, id) {
        try {
            const msg = message(id);
            if (!is_plain_object(msg)) return this.send(msg);
            // A protocol of numbered requests wants a number on this one too. It goes as a
            // request, so its reply is taken and the wait for it is bounded; nobody uses either.
            // Under the connection's owner: the subscriber's may be disposed, which would end
            // the wait at once.
            this.owner.run(() => this.request(msg, undefined)).catch(() => {});
        } catch (e) {
            this.owner.run(() => report(e, 'unsubscribe'));
        }
    }

    /** Sends each subscription again with a new id, as a new connection knows none of them. */
    resubscribe() {
        const subscribers = [...this.subscribers.values()];
        this.subscribers.clear();
        for (const subscriber of subscribers) this.send_subscription(subscriber);
    }

    /** @param {Subscriber} subscriber */
    send_subscription(subscriber) {
        const id = this.next_id++;
        this.subscribers.set(id, subscriber);
        try {
            this.send({ ...subscriber.msg, [this.request_id]: id });
        } catch (e) {
            this.owner.run(() => report(e, 'a subscription'));
        }
    }
}

/**
 * @callback Parsed a message as JSON when it parses, else its text; parsed on the first call
 * @returns {any}
 */

/**
 * @param {string} text
 * @returns {Parsed}
 */
function once_parsed(text) {
    /** @type {{ value: any } | null} */
    let done = null;
    return () => {
        done ??= { value: parse(text) };
        return done.value;
    };
}

/**
 * A message as JSON when it parses, else its text.
 *
 * @param {string} text
 * @returns {any}
 */
function parse(text) {
    try {
        return JSON.parse(text);
    } catch {
        return text;
    }
}
