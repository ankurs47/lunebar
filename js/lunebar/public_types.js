// The types of `lunebar`'s signals and `bar.ws` that config code names, `import type`d from
// 'lunebar'; index.js re-exports them.

/**
 * @template [T=any]
 * @typedef {import('./signal.js').Signal<T>} Signal
 */
/**
 * @template [T=any]
 * @typedef {import('./signal.js').State<T>} State
 */
/**
 * @template [T=any]
 * @typedef {import('./signal.js').Derive<T>} Derive
 */
/**
 * @template [T=any]
 * @typedef {import('./source.js').Source<T>} Source
 */
/** @typedef {import('./ws.js').WebSocket} WebSocket */
/** @typedef {import('./ws.js').Subscription} Subscription */

export {};
