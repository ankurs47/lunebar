// `bar.http` (api.md, "Network"): requests through the process's libsoup session, which caches
// and revalidates, and holds back a host that answered `429`/`503` with `Retry-After`. Ends with
// its owner. A poll's run that gets `X-Poll-Interval` waits at least that long before the next.

import { request as host_request, parse_json } from '../core/host.js';
import { current_owner } from '../reactive/owner.js';
import { stretch_poll } from '../reactive/schedule.js';
import { seconds } from '../reactive/time.js';
import { argument, argument_error, check_options } from '../validate/arguments.js';
import { any, boolean, duration, record_of, string, string_record } from '../validate/checks.js';
import { pick_error } from './pick.js';

const DEFAULT_TIMEOUT_S = 10;
const SENT = {
    query: record_of(any, 'an object of query parameters'),
    headers: string_record,
    body: string,
    json: any,
    timeout: duration,
};
/** The options of a verb's shorthand, which sets the method itself. */
const VERB_OPTIONS = { ...SENT, check: boolean, pick: string };
const OPTIONS = { ...VERB_OPTIONS, method: string };
// A body's shorthands always check the status; only `json` has a `pick`.
const TEXT_OPTIONS = { ...SENT, method: string };
const JSON_OPTIONS = { ...TEXT_OPTIONS, pick: string };

/**
 * @typedef {object} RequestOptions What a request takes: headers, a body, a timeout, caching and a
 *   `pick` program.
 * @property {string} [method] `'GET'` by default
 * @property {Record<string, unknown>} [query] added to the URL; arrays repeat the key, `null`
 *   and `undefined` are left out
 * @property {Record<string, string>} [headers]
 * @property {string} [body]
 * @property {unknown} [json] sent as the body, as JSON
 * @property {number | string} [timeout] 10 s by default
 * @property {boolean} [check] whether a status outside 200–299 rejects; `true` by default
 * @property {string} [pick] a jq program run on a 2xx body; its result is `picked`
 */

/** A response: `json` parses `text` when first read. */
export class HttpResponse {
    /** @type {unknown} */
    #json;
    #parsed = false;

    /**
     * @param {{ status: number, reason: string, headers: Record<string, string>, text: string }} r
     */
    constructor({ status, reason, headers, text }) {
        this.status = status;
        this.reason = reason;
        this.ok = status >= 200 && status < 300;
        /** Lower-case names. */
        this.headers = headers;
        /** Empty when `pick` took the body. */
        this.text = text;
        /** @type {unknown} the `pick` program's result */
        this.picked = undefined;
    }

    get json() {
        if (!this.#parsed) {
            this.#json = JSON.parse(this.text);
            this.#parsed = true;
        }
        return this.#json;
    }
}

/** A status outside 200–299, under `check`. */
export class HttpError extends Error {
    /**
     * @param {string} method
     * @param {string} url
     * @param {HttpResponse} response
     */
    constructor(method, url, response) {
        // Without the query, which may hold a key.
        super(`http ${method} ${url.split('?')[0]}: ${response.status} ${response.reason}`);
        this.name = 'HttpError';
        this.status = response.status;
        this.response = response;
        /** A short text to show: `'404 Not Found'`. */
        this.reason = `${response.status} ${response.reason}`;
    }
}

/**
 * `bar.http.request(url, options)`: a response for any status, or a rejection: `HttpError` for a
 * status outside 200–299 unless `check: false`, an error for a timeout or a failed connection.
 *
 * @param {string} url
 * @param {RequestOptions} [opts]
 * @returns {Promise<HttpResponse>}
 */
export function request(url, opts = {}) {
    return send(url, checked('bar.http.request', OPTIONS, url, opts));
}

/**
 * `bar.http.json(url, options)`: the body parsed as JSON, or `pick`'s result. Rejects as
 * `request` does with `check`, and when the body isn't JSON.
 *
 * @param {string} url
 * @param {Omit<RequestOptions, 'check'>} [opts]
 * @returns {Promise<unknown>}
 */
export function json(url, opts = {}) {
    const given = checked('bar.http.json', JSON_OPTIONS, url, opts);
    return send(url, given).then((r) => (given.pick === undefined ? r.json : r.picked));
}

/**
 * `bar.http.text(url, options)`: the body as text. Rejects as `request` does with `check`.
 *
 * @param {string} url
 * @param {Omit<RequestOptions, 'check' | 'pick'>} [opts]
 * @returns {Promise<string>}
 */
export function text(url, opts = {}) {
    return send(url, checked('bar.http.text', TEXT_OPTIONS, url, opts)).then((r) => r.text);
}

/**
 * The options of a call to `api`, checked with `url`.
 *
 * @param {string} api
 * @param {Record<string, import('../validate/checks.js').Check>} checks
 * @param {unknown} url
 * @param {unknown} opts
 * @returns {RequestOptions}
 */
function checked(api, checks, url, opts) {
    argument(api, http_url, url, 'the URL');
    const given = check_options(api, checks, opts);
    if (given.body !== undefined && given.json !== undefined) {
        throw argument_error(api, 'give body or json, not both');
    }
    return given;
}

/** @type {import('../validate/checks.js').Check} */
const http_url = (v) =>
    typeof v === 'string' && /^https?:\/\//i.test(v) ? null : 'an http:// or https:// URL';

/**
 * `request` with checked options.
 *
 * @param {string} url
 * @param {RequestOptions} opts
 * @returns {Promise<HttpResponse>}
 */
function send(url, opts) {
    const { method = 'GET', check = true } = opts;
    const fields = request_fields(url, method, opts);
    // Taken now: after the first wait, neither the owner nor the caller's line is known.
    const owner = current_owner();
    const site = new Error();
    return host_request(owner, 'http', fields).then(
        (r) => {
            const response = new HttpResponse(r);
            if (r.picked !== null) response.picked = parse_json(r.picked);
            const interval = Number(response.headers['x-poll-interval']);
            if (Number.isFinite(interval) && interval > 0) stretch_poll(owner, interval);
            if (check && !response.ok) throw new HttpError(method, fields.url, response);
            return response;
        },
        (e) => {
            throw pick_error(e, site);
        },
    );
}

/**
 * What the `http` host function takes.
 *
 * @param {string} url
 * @param {string} method
 * @param {RequestOptions} opts
 */
function request_fields(url, method, { query, headers = {}, body, json, timeout, pick }) {
    const sent = { ...headers };
    if (json !== undefined && !has_header(sent, 'content-type')) {
        sent['Content-Type'] = 'application/json';
    }
    return {
        method: method.toUpperCase(),
        url: with_query(url, query),
        headers: sent,
        body: json !== undefined ? JSON.stringify(json) : body,
        timeout: seconds(timeout ?? DEFAULT_TIMEOUT_S),
        pick,
    };
}

/**
 * @param {Record<string, string>} headers
 * @param {string} name in lower case
 */
function has_header(headers, name) {
    return Object.keys(headers).some((key) => key.toLowerCase() === name);
}

/**
 * `url` with `query` appended, encoded.
 *
 * @param {string} url
 * @param {Record<string, unknown> | undefined} query
 */
function with_query(url, query) {
    if (!query) return url;
    const pairs = Object.entries(query).flatMap(([key, value]) =>
        (Array.isArray(value) ? value : [value])
            .filter((v) => v !== undefined && v !== null)
            .map((v) => `${encodeURIComponent(key)}=${encodeURIComponent(String(v))}`),
    );
    if (pairs.length === 0) return url;
    return `${url}${url.includes('?') ? '&' : '?'}${pairs.join('&')}`;
}

/**
 * A verb's shorthand: `bar.http.get(url, options)` and the like.
 *
 * @param {string} method
 * @returns {(url: string, opts?: RequestOptions) => Promise<HttpResponse>}
 */
function verb(method) {
    const api = `bar.http.${method.toLowerCase()}`;
    return (url, opts = {}) => send(url, { ...checked(api, VERB_OPTIONS, url, opts), method });
}

/** `bar.http.get(url, opts)`: a GET; resolves with the response, or rejects past `timeout`. */
export const get = verb('GET');
/** `bar.http.post(url, opts)`: a POST; send a body with `opts.body` or `opts.json`. */
export const post = verb('POST');
/** `bar.http.put(url, opts)`: a PUT. */
export const put = verb('PUT');
/** `bar.http.patch(url, opts)`: a PATCH. */
export const patch = verb('PATCH');
/** `bar.http.delete(url, opts)`: a DELETE. */
const delete_ = verb('DELETE');

export { delete_ as delete };
