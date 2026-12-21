// The types of `lunebar`'s signals and `bar.ws` that config code names, `import type`d from
// 'lunebar'; index.js re-exports them.

/**
 * @template [T=any]
 * @typedef {import('./reactive/signal.js').Signal<T>} Signal A value that changes over time: `get()` reads
 *   it and subscribes the running effect or widget, and `peek()` reads it without subscribing.
 */
/**
 * @template [T=any]
 * @typedef {import('./reactive/signal.js').State<T>} State A writable signal from `bar.state`:
 *   `set(value)`, `update(fn)` and `toggle()` change it.
 */
/**
 * @template [T=any]
 * @typedef {import('./reactive/signal.js').Derive<T>} Derive A signal computed from other signals by
 *   `bar.derive`; it recomputes when what it read changes.
 */
/**
 * @template [T=any]
 * @typedef {import('./reactive/source.js').Source<T>} Source What `bar.source` returns: a signal that runs
 *   its feed while something reads it.
 */
/**
 * @typedef {import('./io/ws.js').WebSocket} WebSocket What `bar.ws` returns: a client with
 *   `connected`, `send` and `close`.
 */
/**
 * @typedef {import('./io/ws.js').Subscription} Subscription A request sent over a WebSocket: `ready`
 *   is its reply, `close` abandons it.
 */

export {};
