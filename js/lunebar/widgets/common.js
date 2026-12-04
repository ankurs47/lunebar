// The common props every widget primitive takes (widgets.md), applied by one function to any
// Gtk.Widget. `dropdown` joins them with the dropdown system (#35).
import Gtk from 'gi://Gtk?version=4.0';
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
 * @param {Gtk.Widget} widget
 * @param {import('./blueprint.js').Blueprint} bp
 * @param {import('./mount.js').Mount} mount
 */
export function apply_common(widget, bp, mount) {
    apply_names(widget, bp, mount);
    bind_prop(bp, 'visible', mount, (v) => widget.set_visible(v));
    bind_prop(bp, 'tooltip', mount, (v) => widget.set_tooltip_markup(v ? String(v) : null));
    bind_prop(bp, 'sensitive', mount, (v) => widget.set_sensitive(v));
    bind_prop(bp, 'hexpand', mount, (v) => widget.set_hexpand(v));
    bind_prop(bp, 'vexpand', mount, (v) => widget.set_vexpand(v));
    bind_prop(bp, 'halign', mount, (v) => widget.set_halign(align(v)));
    bind_prop(bp, 'valign', mount, (v) => widget.set_valign(align(v)));
    connect_handlers(widget, bp, mount);
}

/**
 * `name` and `class` as CSS classes, `id` as the CSS id.
 *
 * @param {Gtk.Widget} widget
 * @param {import('./blueprint.js').Blueprint} bp
 * @param {import('./mount.js').Mount} mount
 */
function apply_names(widget, bp, mount) {
    const { props } = bp;
    if (typeof props.name === 'string') widget.add_css_class(props.name);
    if (typeof props.id === 'string') widget.set_name(props.id);
    if (is_plain_object(props.class)) toggle_classes(widget, bp, mount);
    else replace_classes(widget, bp, mount);
}

/**
 * `class: { critical: low, charging }`: each class on while its value (a value, signal or
 * function) is truthy.
 *
 * @param {Gtk.Widget} widget
 * @param {import('./blueprint.js').Blueprint} bp
 * @param {import('./mount.js').Mount} mount
 */
function toggle_classes(widget, bp, mount) {
    const what = `w.${bp.primitive.type} 'class'`;
    for (const [c, on] of Object.entries(/** @type {object} */ (bp.props.class))) {
        const apply = (/** @type {unknown} */ v) =>
            v ? widget.add_css_class(c) : widget.remove_css_class(c);
        bind(mount.owner, on, apply, `${what} '${c}'`);
    }
}

/**
 * `class: 'a b'`, or a signal or function of it: the classes it added last time are
 * replaced by the new ones.
 *
 * @param {Gtk.Widget} widget
 * @param {import('./blueprint.js').Blueprint} bp
 * @param {import('./mount.js').Mount} mount
 */
function replace_classes(widget, bp, mount) {
    /** @type {string[]} */
    let added = [];
    bind_prop(bp, 'class', mount, (v) => {
        for (const c of added) widget.remove_css_class(c);
        added = class_list(v).filter((c) => !widget.has_css_class(c));
        for (const c of added) widget.add_css_class(c);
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

/** @param {(typeof ALIGN)[number]} v */
function align(v) {
    return {
        start: Gtk.Align.START,
        center: Gtk.Align.CENTER,
        end: Gtk.Align.END,
        fill: Gtk.Align.FILL,
    }[v];
}

/**
 * The `on_*` handlers, as event controllers; a widget with a click or scroll handler gets the
 * `clickable` class (theming.md).
 *
 * @param {Gtk.Widget} widget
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
    if (clicks.length > 0)
        connect_clicks(
            widget,
            clicks.map(([key, button]) => [button, handler(key)]),
        );
    if ('on_scroll' in props) connect_scroll(widget, handler('on_scroll'));
    if ('on_hover' in props) connect_hover(widget, handler('on_hover'));
    if (clicks.length > 0 || 'on_scroll' in props) widget.add_css_class('clickable');
}

/**
 * Click handlers by mouse button. A button's primary click is its `clicked` signal, which keyboard
 * activation also emits; the others are a gesture that fires on release inside the widget.
 *
 * @param {Gtk.Widget} widget
 * @param {[number, () => void][]} handlers
 */
function connect_clicks(widget, handlers) {
    const by_button = new Map(handlers);
    const primary = by_button.get(1);
    if (widget instanceof Gtk.Button && primary) {
        widget.connect('clicked', () => primary());
        by_button.delete(1);
    }
    if (by_button.size === 0) return;
    const gesture = new Gtk.GestureClick({ button: 0 });
    gesture.connect('released', (g, _n, x, y) => {
        const w = g.get_widget();
        if (w?.contains(x, y)) by_button.get(g.get_current_button())?.();
    });
    widget.add_controller(gesture);
}

/**
 * `on_scroll(dir)`, once per step; GTK accumulates touchpad scrolling into steps.
 *
 * @param {Gtk.Widget} widget
 * @param {(dir: string) => void} fn
 */
function connect_scroll(widget, fn) {
    const flags = Gtk.EventControllerScrollFlags;
    const scroll = new Gtk.EventControllerScroll({ flags: flags.BOTH_AXES | flags.DISCRETE });
    scroll.connect('scroll', (_c, dx, dy) => {
        for (const dir of scroll_steps(dx, dy)) fn(dir);
        return true;
    });
    widget.add_controller(scroll);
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

/**
 * `on_hover(inside)` as the pointer enters and leaves.
 *
 * @param {Gtk.Widget} widget
 * @param {(inside: boolean) => void} fn
 */
function connect_hover(widget, fn) {
    const motion = new Gtk.EventControllerMotion();
    motion.connect('enter', () => fn(true));
    motion.connect('leave', () => fn(false));
    widget.add_controller(motion);
}
