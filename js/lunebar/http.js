// `bar.http` (api.md, "Network"): requests through the process's libsoup session, which caches
// and revalidates, and holds back a host that answered `429`/`503` with `Retry-After`. Ends with
// its owner. A poll's run that gets `X-Poll-Interval` waits at least that long before the next.
import { abortable } from './abortable.js';
import { call } from './host.js';
import { current_owner } from './owner.js';
import { pick_error } from './pick.js';
import { stretch_poll } from './poll.js';
import { seconds } from './time.js';

const DEFAULT_TIMEOUT_S = 10;

/**
 * @typedef {object} RequestOptions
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
    const { method = 'GET', check = true } = opts;
    const fields = request_fields(url, method, opts);
    // Taken now: after the first wait, neither the owner nor the caller's line is known.
    const owner = current_owner();
    const site = new Error();
    return abortable((token) => call('http', fields, token), owner).then(
        (/** @type {any} */ r) => {
            const response = new HttpResponse(r);
            if (r.picked !== null) response.picked = JSON.parse(r.picked);
            const interval = Number(response.headers['x-poll-interval']);
            if (interval > 0) stretch_poll(owner, interval);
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
    if (typeof url !== 'string') throw new Error('http: the URL as a string');
    if (body !== undefined && json !== undefined) throw new Error('http: give body or json');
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
    return (url, opts = {}) => request(url, { ...opts, method });
}

export const get = verb('GET');
export const post = verb('POST');
export const put = verb('PUT');
export const patch = verb('PATCH');
const delete_ = verb('DELETE');

export { delete_ as delete };
