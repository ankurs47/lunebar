// The common props every widget primitive takes (widgets.md), applied by one function to any
// widget. `dropdown` joins them with the dropdown system (#35).
import { is_plain_object } from '../config.js';
import { call } from '../task.js';
import { bind, bind_prop } from './bind.js';
import { boolean, callback, classes, fixed, name, one_of, text, value } from './props.js';

const ALIGN = /** @type {const} */ (['start', 'center', 'end', 'fill']);
const CLICKS = /** @type {const} */ ([
    ['on_click', 1],
    ['on_middle_click', 2],
    ['on_right_click', 3],
]);

/** The props every primitive takes (widgets.md, "Common props"), by name. */
export const COMMON_PROPS = {
    name: fixed(name),
    class: value(classes),
    id: fixed(name),
    visible: value(boolean),
    tooltip: value(text),
    sensitive: value(boolean),
    hexpand: value(boolean),
    vexpand: value(boolean),
    halign: value(one_of(...ALIGN)),
    valign: value(one_of(...ALIGN)),
    on_click: fixed(callback),
    on_right_click: fixed(callback),
    on_middle_click: fixed(callback),
    on_scroll: fixed(callback),
    on_hover: fixed(callback),
};

/**
 * Applies the common props of `bp` to `widget`, binding the reactive ones under the mount's owner.
 *
 * @param {import('./widget.js').Widget} widget
 * @param {import('./blueprint.js').Blueprint} bp
 * @param {import('./mount.js').Mount} mount
 */
export function apply_common(widget, bp, mount) {
    apply_names(widget, bp, mount);
    bind_prop(bp, 'visible', mount, (v) => widget.set('visible', v));
    bind_prop(bp, 'tooltip', mount, (v) => widget.set('tooltip_markup', v ? String(v) : null));
    // The rest are properties of the same name and values (alignments are GTK's enum nicks).
    for (const prop of ['sensitive', 'hexpand', 'vexpand', 'halign', 'valign']) {
        bind_prop(bp, prop, mount, (v) => widget.set(prop, v));
    }
    connect_handlers(widget, bp, mount);
}

/**
 * `name` and `class` as CSS classes, `id` as the CSS id.
 *
 * @param {import('./widget.js').Widget} widget
 * @param {import('./blueprint.js').Blueprint} bp
 * @param {import('./mount.js').Mount} mount
 */
function apply_names(widget, bp, mount) {
    const { props } = bp;
    if (typeof props.name === 'string') widget.add_class(props.name);
    if (typeof props.id === 'string') widget.set('name', props.id);
    if (is_plain_object(props.class)) toggle_classes(widget, bp, mount);
    else replace_classes(widget, bp, mount);
}

/**
 * `class: { critical: low, charging }`: each class on while its value (a value, signal or
 * function) is truthy.
 *
 * @param {import('./widget.js').Widget} widget
 * @param {import('./blueprint.js').Blueprint} bp
 * @param {import('./mount.js').Mount} mount
 */
function toggle_classes(widget, bp, mount) {
    const what = `w.${bp.primitive.type} 'class'`;
    for (const [c, on] of Object.entries(/** @type {object} */ (bp.props.class))) {
        const apply = (/** @type {unknown} */ v) =>
            v ? widget.add_class(c) : widget.remove_class(c);
        bind(mount.owner, on, apply, `${what} '${c}'`);
    }
}

/**
 * `class: 'a b'`, or a signal or function of it: the classes it added last time are
 * replaced by the new ones.
 *
 * @param {import('./widget.js').Widget} widget
 * @param {import('./blueprint.js').Blueprint} bp
 * @param {import('./mount.js').Mount} mount
 */
function replace_classes(widget, bp, mount) {
    /** @type {string[]} */
    let added = [];
    bind_prop(bp, 'class', mount, (v) => {
        widget.remove_class(...added);
        added = class_list(v).filter((c) => !widget.has_class(c));
        widget.add_class(...added);
    });
}

/**
 * `'a b'`, `{ a: true, b: false }` or null, as a list of class names.
 *
 * @param {string | Record<string, unknown> | null | undefined} v
 * @returns {string[]}
 */
export function class_list(v) {
    if (v == null) return [];
    if (is_plain_object(v)) return Object.keys(v).filter((c) => v[c]);
    return v.split(/\s+/).filter((c) => c !== '');
}

/**
 * The `on_*` handlers; a widget with a click or scroll handler gets the `clickable` class
 * (theming.md).
 *
 * @param {import('./widget.js').Widget} widget
 * @param {import('./blueprint.js').Blueprint} bp
 * @param {import('./mount.js').Mount} mount
 */
function connect_handlers(widget, bp, mount) {
    const { props } = bp;
    const handler = (/** @type {string} */ key) => {
        const fn = /** @type {Function} */ (props[key]);
        const what = `w.${bp.primitive.type} ${key}`;
        return (/** @type {any[]} */ ...args) => call(mount.owner, what, fn, ...args);
    };
    const clicks = CLICKS.filter(([key]) => key in props);
    if (clicks.length > 0) {
        connect_clicks(
            widget,
            clicks.map(([key, button]) => [button, handler(key)]),
        );
    }
    if ('on_scroll' in props) {
        const fn = handler('on_scroll');
        widget.on('scroll', ({ dx, dy }) => {
            for (const dir of scroll_steps(dx, dy)) fn(dir);
        });
    }
    if ('on_hover' in props) widget.on('hover', handler('on_hover'));
    if (clicks.length > 0 || 'on_scroll' in props) widget.add_class('clickable');
}

/**
 * Click handlers by mouse button. A button's primary click is its `clicked` signal, which keyboard
 * activation also emits; the others fire on release inside the widget.
 *
 * @param {import('./widget.js').Widget} widget
 * @param {[number, () => void][]} handlers
 */
function connect_clicks(widget, handlers) {
    const by_button = new Map(handlers);
    const primary = by_button.get(1);
    if (widget.type === 'button' && primary) {
        widget.on('clicked', () => primary());
        by_button.delete(1);
    }
    if (by_button.size > 0) widget.on('click', (button) => by_button.get(button)?.());
}

/**
 * The directions a discrete scroll event moves in, one per step.
 *
 * @param {number} dx
 * @param {number} dy
 * @returns {string[]}
 */
export function scroll_steps(dx, dy) {
    const steps = (/** @type {number} */ d, /** @type {string} */ neg, /** @type {string} */ pos) =>
        Array(Math.round(Math.abs(d))).fill(d < 0 ? neg : pos);
    return [...steps(dy, 'up', 'down'), ...steps(dx, 'left', 'right')];
}
