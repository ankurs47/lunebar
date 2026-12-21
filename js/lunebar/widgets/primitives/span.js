// How many grid columns a widget spans (the `span` common prop, widgets.md). A leaf module, so
// common.js and grid.js both use it without importing each other.

/** @type {WeakMap<object, number>} */
const spans = new WeakMap();
/** @type {WeakMap<object, () => void>} */
const listeners = new WeakMap();

/**
 * @param {object} widget
 * @returns {number} 1 unless set
 */
export function span_of(widget) {
    return spans.get(widget) ?? 1;
}

/**
 * Sets the span and tells the grid holding the widget, if any.
 *
 * @param {object} widget
 * @param {number} n
 */
export function set_span(widget, n) {
    spans.set(widget, Math.max(1, Math.round(n)));
    listeners.get(widget)?.();
}

/**
 * Calls `fn` when the widget's span changes, until `unwatch_span`.
 *
 * @param {object} widget
 * @param {() => void} fn
 */
export function watch_span(widget, fn) {
    listeners.set(widget, fn);
}

/** @param {object} widget */
export function unwatch_span(widget) {
    listeners.delete(widget);
}
