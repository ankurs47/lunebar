// Building blueprints (api.md, "Widget syntax"): each mount (a bar on an output, a dropdown open, a
// `w.each` row) builds them into fresh GTK widgets with a `Mount`, which carries the context
// components get and the owner everything built belongs to.

import { report } from '../../core/report.js';
import { IconRef } from '../../icons/icon.js';
import { Owner } from '../../reactive/owner.js';
import { is_thenable, Signal } from '../../reactive/signal.js';
import { call } from '../../reactive/task.js';
import { Blueprint, flat_children } from './blueprint.js';
import { is_empty } from './props.js';
import { Range } from './range.js';
import { Widget } from './widget.js';

/**
 * What a component function is called with: the output and the bar it's built for.
 *
 * @typedef {{ output: import('../../runtime/outputs.js').Output, bar: string }} Context
 *
 * The dropdown a mount is built in: what closes it, the owner of the widget it hangs from, for
 * work started in it that should outlive it (a menu item that waits), and the height its content
 * scrolls past (null for none known), which `w.panel` caps its body at.
 *
 * @typedef {{ close: () => void, anchor_owner: Owner, max_height: number | null }} InDropdown
 */

/** @type {(child: any) => import('./blueprint.js').Child} */
let build_icon_child = () => {
    throw new Error('w.icon is not loaded');
};
/** @type {(text: any, props?: Record<string, unknown>) => any} */
let make_label = () => {
    throw new Error('w.label is not loaded');
};

/**
 * Registered by primitives/icon.js and label.js as they load: mount.js builds them without
 * importing them, which would close an import cycle through common.js.
 *
 * @param {{ icon?: typeof build_icon_child, label?: typeof make_label }} builders
 */
export function register_leaf_builders({ icon, label }) {
    if (icon) build_icon_child = icon;
    if (label) make_label = label;
}

/** What an owner provides (`owner.provide`) for the dropdown everything under it is built in. */
export const DROPDOWN = Symbol('dropdown');

/**
 * The dropdown `owner` is built in, if any.
 *
 * @param {Owner} owner
 * @returns {InDropdown | null}
 */
export function dropdown_of(owner) {
    return owner.context(DROPDOWN) ?? null;
}

export class Mount {
    /**
     * @param {{ output?: import('../../runtime/outputs.js').Output | null, bar?: string | null,
     *   position?: 'top' | 'bottom' | null, owner: Owner }} opts `position` is the bar's edge,
     *   which dropdowns open away from
     */
    constructor({ output = null, bar = null, position = null, owner }) {
        this.output = output;
        this.bar = bar;
        this.position = position;
        this.owner = owner;
    }

    /**
     * The dropdown this mount is built in, if any: what its owner or one above it provided.
     *
     * @returns {InDropdown | null}
     */
    get dropdown() {
        return dropdown_of(this.owner);
    }

    /**
     * What components are called with: `{ output, bar }`.
     *
     * @returns {Context}
     */
    get context() {
        return /** @type {Context} */ ({ output: this.output, bar: this.bar });
    }

    /**
     * A new widget, belonging to the mount's owner.
     *
     * @param {import('./widget.js').WidgetType} type
     * @param {Record<string, unknown>} [props]
     */
    widget(type, props) {
        return new Widget(this.owner, type, props);
    }

    /**
     * Listens to `event` on `widget` for as long as the mount's owner lives.
     *
     * @param {Widget} widget
     * @param {string} event
     * @param {import('./widget.js').Listener} fn
     */
    on(widget, event, fn) {
        return widget.on(this.owner, event, fn);
    }

    /**
     * The same place under `owner`.
     *
     * @param {Owner} owner
     */
    with_owner(owner) {
        const { output, bar, position } = this;
        return new Mount({ output, bar, position, owner });
    }
}

/**
 * Builds a child into one widget, for a place that takes a single widget (a button's child, a
 * dropdown's content). Text is a label; a component or structure primitive, which may make any
 * number of widgets, is wrapped in a column.
 *
 * @param {import('./blueprint.js').Child} child
 * @param {Mount} mount
 * @returns {Widget}
 */
export function build(child, mount) {
    if (child instanceof IconRef) return build(build_icon_child(child), mount);
    if (child instanceof Signal) return build(signal_label(child), mount);
    if (!(child instanceof Blueprint) && typeof child !== 'function') {
        return build(make_label(child), mount);
    }
    if (child instanceof Blueprint && !child.primitive.structure) {
        return mount.owner.run(() => child.primitive.build(child, mount));
    }
    return box_of([child], mount, 'vertical');
}

/**
 * A signal child's label, hidden while it's pending, `null`, `false` or `''`, as a static `null`
 * is skipped; `0` shows.
 *
 * @param {Signal} signal
 */
function signal_label(signal) {
    return make_label(
        () => {
            const v = signal.get();
            return v === false ? null : v;
        },
        { visible: () => !signal.pending.get() && !is_empty(signal.get()) },
    );
}

/**
 * Builds `children` into `widget`, a box or anything else that places children as one does.
 *
 * @param {Widget} widget
 * @param {readonly unknown[]} children
 * @param {Mount} mount
 */
export function fill_box(widget, children, mount) {
    fill(new Range(box_host(widget)), children, mount);
}

/**
 * A new box of `children`, belonging to the mount's owner.
 *
 * @param {readonly unknown[]} children
 * @param {Mount} mount
 * @param {'horizontal' | 'vertical'} [orientation]
 */
export function box_of(children, mount, orientation = 'horizontal') {
    const box = mount.widget('box', { orientation });
    fill_box(box, children, mount);
    return box;
}

/**
 * Sets `widget`'s child to `bp`'s one child, or its several in a column; nothing when it has none.
 *
 * @param {Widget} widget
 * @param {Blueprint} bp
 * @param {Mount} mount
 */
export function set_child(widget, bp, mount) {
    if (bp.children.length > 0) widget.set('child', build(single(bp), mount));
}

/**
 * The one child of a container that holds one (`w.scroll`, `w.revealer`): several given are put
 * in a column.
 *
 * @param {import('./blueprint.js').Blueprint} bp
 * @returns {import('./blueprint.js').Child}
 */
export function single(bp) {
    if (bp.children.length === 1) return bp.children[0];
    return () => bp.children;
}

/**
 * Builds `children` into `range`, in order.
 *
 * @param {Range} range
 * @param {readonly unknown[]} children
 * @param {Mount} mount
 */
export function fill(range, children, mount) {
    for (const child of children) {
        if (child instanceof Blueprint) build_blueprint(range, child, mount);
        else if (typeof child === 'function') build_component(range, child, mount);
        else range.append(build(/** @type {import('./blueprint.js').Child} */ (child), mount));
    }
}

/**
 * @param {Range} range
 * @param {Blueprint} bp
 * @param {Mount} mount
 */
function build_blueprint(range, bp, mount) {
    if (!bp.primitive.structure) {
        range.append(build(bp, mount));
        return;
    }
    const nested = new Range(range.host);
    range.append(nested);
    mount.owner.run(() => bp.primitive.build(bp, mount, nested));
}

/**
 * Calls a component once, under an owner of its own, and builds what it returns.
 *
 * @param {Range} range
 * @param {Function} component
 * @param {Mount} mount
 */
function build_component(range, component, mount) {
    const owner = new Owner(mount.owner);
    const result = call(owner, 'a component', component, mount.context);
    const children = as_children(result, 'a component');
    fill(range, children, mount.with_owner(owner));
}

/**
 * What a component or branch returned, as children; anything that isn't a child is reported and
 * dropped. A Promise is an error: building is synchronous.
 *
 * @param {unknown} result
 * @param {string} what for the log
 * @returns {import('./blueprint.js').Child[]}
 */
export function as_children(result, what) {
    if (is_thenable(result)) {
        report(
            new Error(
                `${what} returned a Promise; build widgets at once and fill them from signals`,
            ),
            what,
        );
        return [];
    }
    const { children, bad } = flat_children([result]);
    if (bad) {
        report(
            new Error(
                `${what} returned ${typeof bad.value}, not a widget, text, a signal or a function`,
            ),
            what,
        );
    }
    return children;
}

/**
 * A box's children as a range's host.
 *
 * @param {Widget} box
 * @returns {import('./range.js').Host}
 */
export function box_host(box) {
    return {
        place: (widget, after) => box.place(widget, after),
        remove: (widget) => box.remove(widget),
    };
}
