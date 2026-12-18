// The common props every widget primitive takes (widgets.md), applied by one function to any
// widget; their descriptors are in common_props.js.

import { mismatch } from '../arguments.js';
import { classes, is_live_command } from '../checks.js';
import { a, is_plain_object } from '../config.js';
import { report } from '../report.js';
import { is_writable, peek_of } from '../signal.js';
import { spawn } from '../streams.js';
import { call } from '../task.js';
import { Anchor } from './anchor.js';
import { bind, bind_prop, bind_props } from './bind.js';
import { as_spec } from './dropdown.js';
import { class_list } from './props.js';
import { report_at } from './site.js';
import { set_span } from './span.js';
import { apply_status } from './status.js';
import { as_tooltip, tooltip_check } from './tooltip.js';
import { gtk_limit, Widget } from './widget.js';

/**
 * The widgets whose GTK widget lays its children out with a layout manager. GTK presents a
 * popover again, at its content's new size, only as such an anchor is allocated: on any other
 * (an image, a label) a dropdown keeps the size it opened at and clips what unfolds in it.
 */
const PRESENTS_POPOVERS = new Set(['box', 'button', 'grid', 'overlay']);
const CLICKS = /** @type {const} */ ([
    ['on_click', 1],
    ['on_middle_click', 2],
    ['on_right_click', 3],
]);

/** The common props that are GTK properties of the same name (alignments are its enum nicks). */
const SAME_NAMED = Object.freeze({
    visible: 'visible',
    sensitive: 'sensitive',
    hexpand: 'hexpand',
    vexpand: 'vexpand',
    halign: 'halign',
    valign: 'valign',
});

/** The common props whose value is a closed-set name, added as the class `<prop>-<name>`. */
const NAMED_CLASS_PROPS = /** @type {const} */ (['tone', 'emphasis', 'variant', 'size', 'surface']);

/**
 * Applies the common props of `bp` to `widget`, binding the reactive ones under the mount's owner;
 * returns what goes in the parent: `widget`, or a box holding it when it has a dropdown but
 * can't anchor one (`PRESENTS_POPOVERS`), which then takes the common props.
 *
 * @param {Widget} leaf
 * @param {import('./blueprint.js').Blueprint} bp
 * @param {import('./mount.js').Mount} mount
 * @param {import('./confirm.js').Confirmation | null} [confirm] the control's `confirm`
 * @returns {Widget}
 */
export function apply_common(leaf, bp, mount, confirm = null) {
    const widget = anchor_for(leaf, bp, mount);
    apply_names(widget, bp, mount);
    apply_class_props(widget, bp, mount);
    const spec = as_spec(bp.props.dropdown);
    const anchor = spec ? new Anchor(widget, bp, spec, mount) : null;
    const { visible, ...packing } = SAME_NAMED;
    bind_props(widget, bp, mount, packing);
    bind_prop(bp, 'min_width', mount, (v) => widget.set('width_request', gtk_limit(v)));
    bind_prop(bp, 'min_height', mount, (v) => widget.set('height_request', gtk_limit(v)));
    // An anchor stays shown while its own dropdown is open (dropdowns.md, "Behaviour").
    bind_prop(bp, 'visible', mount, (v) => (anchor ? anchor.show(v) : widget.set(visible, v)));
    apply_tooltips(widget, bp, mount, confirm?.prompt ?? null);
    bind_prop(bp, 'span', mount, (v) => set_span(widget, v));
    connect_handlers(widget, bp, mount, anchor, confirm?.guard ?? ((run) => run));
    return widget;
}

/** @typedef {(run: () => unknown) => () => unknown} Guard */

/**
 * The tooltip props, or the `status` prop's tooltip; while `prompt` holds text (`confirm` armed),
 * it shows instead, and the tooltip last set comes back when it goes.
 *
 * @param {Widget} widget
 * @param {import('./blueprint.js').Blueprint} bp
 * @param {import('./mount.js').Mount} mount
 * @param {import('../signal.js').Signal<string | null> | null} prompt
 */
function apply_tooltips(widget, bp, mount, prompt) {
    /** @type {[string, string | null]} */
    let last = ['tooltip_text', null];
    const set = (/** @type {string} */ property, /** @type {string | null} */ v) => {
        last = [property, v];
        if (prompt?.peek() == null) widget.set(property, v);
    };
    if (prompt) {
        const show = (/** @type {string | null} */ p) =>
            p === null ? widget.set(...last) : widget.set('tooltip_text', p);
        bind(mount.owner, prompt, show, "the 'confirm' prompt");
    }
    if ('status' in bp.props) apply_status(widget, bp, mount, set);
    else {
        bind_prop(bp, 'tooltip_markup', mount, (v) => set('tooltip_markup', v ? String(v) : null));
        if ('tooltip' in bp.props) bind_tooltip(bp, mount, (v) => set('tooltip_text', v));
    }
}

/**
 * Binds the `tooltip` prop, text or structured (`as_tooltip`), as `bind_prop` binds a prop:
 * a value of the wrong shape is reported, a pending one clears it.
 *
 * @param {import('./blueprint.js').Blueprint} bp
 * @param {import('./mount.js').Mount} mount
 * @param {(v: string | null) => void} apply
 */
function bind_tooltip(bp, mount, apply) {
    const what = `w.${bp.primitive.type} 'tooltip'`;
    const show = (/** @type {unknown} */ v) => {
        const expected = tooltip_check(v);
        if (expected)
            report_at(
                bp.site,
                `w.${bp.primitive.type}: ${mismatch("'tooltip'", expected, v)}`,
                'a prop',
            );
        else apply(v == null || v === '' ? null : String(v));
    };
    bind(mount.owner, as_tooltip(bp.props.tooltip), show, what, () => apply(null));
}

/**
 * `leaf`, or a box holding it when it has a dropdown and can't anchor one.
 *
 * @param {Widget} leaf
 * @param {import('./blueprint.js').Blueprint} bp
 * @param {import('./mount.js').Mount} mount
 */
function anchor_for(leaf, bp, mount) {
    if (!as_spec(bp.props.dropdown) || PRESENTS_POPOVERS.has(leaf.type)) return leaf;
    const box = mount.widget('box');
    box.add_class('anchor');
    box.place(leaf, null);
    return box;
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
    // `['card', q.trend, { problem }]`: each part on its own.
    const parts = Array.isArray(props.class) ? props.class : [props.class];
    for (const part of parts) {
        if (is_plain_object(part)) toggle_classes(widget, bp, mount, part);
        else replace_classes(widget, bp, mount, part);
    }
}

/**
 * The `tone`, `emphasis`, `variant`, `size` and `surface` props (widgets.md): each name in their
 * closed set becomes the class `<prop>-<name>` (`.tone-danger`), replaced as the value changes.
 * Any tone also adds `toned`, so base.css can colour toned text and icons, and mix the tone with
 * an emphasis, in one rule rather than one per tone.
 *
 * @param {import('./widget.js').Widget} widget
 * @param {import('./blueprint.js').Blueprint} bp
 * @param {import('./mount.js').Mount} mount
 */
function apply_class_props(widget, bp, mount) {
    for (const key of NAMED_CLASS_PROPS) {
        /** @type {string | null} */
        let added = null;
        bind_prop(bp, key, mount, (v) => {
            if (added) widget.remove_class(added);
            added = v == null ? null : `${key}-${v}`;
            if (added) widget.add_class(added);
            if (key !== 'tone') return;
            if (added) widget.add_class('toned');
            else widget.remove_class('toned');
        });
    }
}

/**
 * `class: { critical: low, charging }`: each class on while its value (a value, signal or
 * function) is truthy.
 *
 * @param {import('./widget.js').Widget} widget
 * @param {import('./blueprint.js').Blueprint} bp
 * @param {import('./mount.js').Mount} mount
 * @param {Record<string, unknown>} conditions
 */
function toggle_classes(widget, bp, mount, conditions) {
    const what = `w.${bp.primitive.type} 'class'`;
    for (const [c, on] of Object.entries(conditions)) {
        const apply = (/** @type {unknown} */ v) =>
            v ? widget.add_class(c) : widget.remove_class(c);
        bind(mount.owner, on, apply, `${what} '${c}'`, () => widget.remove_class(c));
    }
}

/**
 * `class: 'a b'`, or a signal or function of it: the classes it added last time are
 * replaced by the new ones.
 *
 * @param {import('./widget.js').Widget} widget
 * @param {import('./blueprint.js').Blueprint} bp
 * @param {import('./mount.js').Mount} mount
 * @param {unknown} given
 */
function replace_classes(widget, bp, mount, given) {
    const what = `w.${bp.primitive.type} 'class'`;
    /** @type {string[]} */
    let added = [];
    const apply = (/** @type {unknown} */ v) => {
        const expected = classes(v);
        if (expected) {
            report_at(bp.site, `w.${bp.primitive.type}: ${mismatch("'class'", expected, v)}`, what);
            return;
        }
        widget.remove_class(...added);
        added = class_list(v).filter((c) => !widget.has_class(c));
        widget.add_class(...added);
    };
    bind(mount.owner, given, apply, what, () => apply(null));
}

/**
 * The `on_*` handlers and the dropdown, which replaces the handler for the button that opens it; a
 * widget with a primary click action (`on_click`, or a dropdown the left button opens) gets the
 * `clickable` class (theming.md); `on_scroll`, a middle or right click alone doesn't. Hover says a
 * click does something, so a widget that only scrolls (the calendar's month, the workspaces)
 * doesn't light up as a whole.
 *
 * @param {import('./widget.js').Widget} widget
 * @param {import('./blueprint.js').Blueprint} bp
 * @param {import('./mount.js').Mount} mount
 * @param {Anchor | null} anchor the widget's dropdown
 * @param {Guard} guard
 */
function connect_handlers(widget, bp, mount, anchor, guard) {
    const { props } = bp;
    const self = self_of(anchor);
    const handler = (/** @type {string} */ key) => handler_of(bp, key, mount, self);
    const clicks = clicks_of(props, handler, anchor, guard);
    if (clicks.length > 0) connect_clicks(widget, clicks, mount);
    if ('on_scroll' in props) {
        const fn = handler('on_scroll');
        mount.on(widget, 'scroll', ({ dx, dy }) => {
            for (const dir of scroll_steps(dx, dy)) fn(dir);
        });
    }
    if ('on_hover' in props) mount.on(widget, 'hover', handler('on_hover'));
    const primary = clicks.some(([b]) => b === 1);
    if (primary) widget.add_class('clickable');
}

/**
 * The click handlers by mouse button: the `on_*` click props, `on_click` through `guard`, and the
 * dropdown's toggle in place of its button's.
 *
 * @param {Record<string, unknown>} props
 * @param {(key: string) => (...args: any[]) => unknown} handler
 * @param {Anchor | null} anchor
 * @param {Guard} guard
 * @returns {[number, () => unknown][]}
 */
function clicks_of(props, handler, anchor, guard) {
    /** @type {[number, () => unknown][]} */
    const clicks = CLICKS.filter(([key]) => key in props).map(([key, b]) => [
        b,
        key === 'on_click' ? guard(handler(key)) : handler(key),
    ]);
    if (!anchor || anchor.button === null) return clicks;
    const opens = anchor.button;
    return [...clicks.filter(([b]) => b !== opens), [opens, () => anchor.toggle()]];
}

/**
 * What a common handler gets last: the widget, as `self.dropdown.open()`.
 *
 * @typedef {{ dropdown: { open: () => void, close: () => void } | null }} Self
 */

/**
 * @param {Anchor | null} anchor
 * @returns {Self}
 */
function self_of(anchor) {
    const dropdown = anchor && { open: () => anchor.open(), close: () => anchor.close() };
    return Object.freeze({ dropdown: dropdown && Object.freeze(dropdown) });
}

/**
 * The handler prop `key` of `bp` as a function to call: a command runs as `run_command` does, a
 * function under the mount's owner, its throw reported and a generator run as a task. With
 * `self`, a function gets it after its own arguments.
 *
 * @param {import('./blueprint.js').Blueprint} bp
 * @param {string} key a prop the blueprint has
 * @param {import('./mount.js').Mount} mount
 * @param {Self} [self]
 * @returns {(...args: any[]) => unknown}
 */
export function handler_of(bp, key, mount, self) {
    const given = bp.props[key];
    if (is_live_command(given)) return () => run_command(given, mount.dropdown);
    const fn = /** @type {Function} checked by the prop */ (given);
    const what = `w.${bp.primitive.type} ${key}`;
    const last = self ? [self] : [];
    return (...args) => call(mount.owner, what, fn, ...args, ...last);
}

/**
 * What an input (`w.slider`, `w.switch`) calls with the value the user asks for: its handler prop
 * `handler` when given, else `set` of its writable value, the prop `key`.
 *
 * @param {import('./blueprint.js').Blueprint} bp
 * @param {string} key
 * @param {string} handler
 * @param {import('./mount.js').Mount} mount
 * @returns {(v: unknown) => unknown}
 */
export function input_of(bp, key, handler, mount) {
    if (handler in bp.props) return handler_of(bp, handler, mount);
    const value = bp.props[key];
    // Checked at the call (`needs_input`).
    if (!is_writable(value)) throw new Error(`w.${bp.primitive.type}: nothing to set`);
    const what = `w.${bp.primitive.type} '${key}'`;
    return (v) => call(mount.owner, what, () => value.set(v));
}

/**
 * A `w.define` input's `check` (define.js): it needs the option `handler`, or a writable signal as
 * the first content argument.
 *
 * @param {string} handler
 * @returns {(content: unknown[], options: Record<string, unknown>) => string | null}
 */
export function needs_setter(handler) {
    return ([value], options) =>
        handler in options || is_writable(value)
            ? null
            : `give ${handler}, or a writable signal to set`;
}

/**
 * An input's `check` (blueprint.js): it needs `handler`, or a writable value as the prop `key`.
 *
 * @param {string} key
 * @param {string} handler
 * @returns {(props: Record<string, unknown>) => string | null}
 */
export function needs_input(key, handler) {
    return (props) =>
        handler in props || is_writable(props[key])
            ? null
            : `give ${handler}, or a writable signal to set`;
}

/**
 * A command handler: spawns `cmd` with its signals and functions read now, then closes the
 * dropdown the widget is in, as a click on a menu item does. A part that isn't text then is
 * reported, and nothing runs.
 *
 * @param {unknown[]} cmd checked by `is_live_command`
 * @param {import('./mount.js').InDropdown | null} dropdown the one the widget is in
 */
export function run_command(cmd, dropdown) {
    try {
        spawn_items(cmd);
    } catch (e) {
        report(e, 'a command');
    }
    dropdown?.close();
}

/**
 * Spawns `cmd` with its parts read now; throws when a part throws or isn't text.
 *
 * @param {unknown[]} cmd
 */
function spawn_items(cmd) {
    const argv = cmd.map((p) => (typeof p === 'function' ? p() : peek_of(p)));
    const bad = argv.findIndex((a) => typeof a !== 'string' && typeof a !== 'number');
    if (bad >= 0) throw new Error(`a command's item ${bad} is ${a(argv[bad])}, not text`);
    spawn(argv.map(String));
}

/**
 * Click handlers by mouse button. A button's primary click is its `clicked` signal, which keyboard
 * activation also emits; the others fire on release inside the widget.
 *
 * @param {import('./widget.js').Widget} widget
 * @param {[number, () => void][]} handlers
 * @param {import('./mount.js').Mount} mount
 */
function connect_clicks(widget, handlers, mount) {
    const by_button = new Map(handlers);
    const primary = by_button.get(1);
    if (widget.type === 'button' && primary) {
        mount.on(widget, 'clicked', () => primary());
        by_button.delete(1);
    }
    if (by_button.size > 0) mount.on(widget, 'click', (button) => by_button.get(button)?.());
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
 * A scroll step as a move of one: up or right is +1 (more, as volume), down or left -1. With
 * `down_is_next`, down is +1 and up -1 (the next in a list, as workspaces).
 *
 * @param {string} dir from `scroll_steps`
 * @param {boolean} [down_is_next]
 */
export function scroll_sign(dir, down_is_next = false) {
    if (dir === 'right' || dir === (down_is_next ? 'down' : 'up')) return 1;
    return -1;
}
