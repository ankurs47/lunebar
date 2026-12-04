// Building blueprints (api.md, "Widget syntax"): each mount (a bar on an output, a dropdown open, a
// `w.each` row) builds them into fresh GTK widgets with a `Mount`, which carries the context
// components get and the owner everything built belongs to.
import Gtk from 'gi://Gtk?version=4.0';
import { Owner } from '../owner.js';
import { report } from '../report.js';
import { is_thenable } from '../signal.js';
import { call } from '../task.js';
import { Blueprint, is_child } from './blueprint.js';
import { label } from './label.js';
import { Range } from './range.js';

export class Mount {
    /**
     * @param {{ output?: object | null, bar?: string | null, owner: Owner }} opts
     */
    constructor({ output = null, bar = null, owner }) {
        this.output = output;
        this.bar = bar;
        this.owner = owner;
    }

    /** What components are called with: `{ output, bar }`. */
    get context() {
        return { output: this.output, bar: this.bar };
    }

    /** @param {Owner} owner */
    with_owner(owner) {
        return new Mount({ output: this.output, bar: this.bar, owner });
    }
}

/**
 * Builds a child into one widget, for a place that takes a single widget (a button's child, a
 * dropdown's content). Text is a label; a component or structure primitive, which may make any
 * number of widgets, is wrapped in a column.
 *
 * @param {import('./blueprint.js').Child} child
 * @param {Mount} mount
 * @returns {Gtk.Widget}
 */
export function build(child, mount) {
    if (!(child instanceof Blueprint) && typeof child !== 'function') {
        return build(label(child), mount);
    }
    if (child instanceof Blueprint && !child.primitive.structure) {
        return mount.owner.run(() => child.primitive.build(child, mount));
    }
    const column = new Gtk.Box({ orientation: Gtk.Orientation.VERTICAL });
    fill(new Range(box_host(column)), [child], mount);
    return column;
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
 * @returns {unknown[]}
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
    const flat = [result].flat(Infinity).filter((c) => c != null && typeof c !== 'boolean');
    const bad = flat.find((c) => !is_child(c));
    if (bad !== undefined) {
        report(
            new Error(`${what} returned ${typeof bad}, not a widget, text, a signal or a function`),
            what,
        );
        return flat.filter(is_child);
    }
    return flat;
}

/**
 * A box's children as a range's host.
 *
 * @param {Gtk.Box} box
 * @returns {import('./range.js').Host}
 */
export function box_host(box) {
    return {
        place: (widget, after) => {
            if (widget.get_parent() !== box) box.insert_child_after(widget, after);
            else if (widget.get_prev_sibling() !== after) box.reorder_child_after(widget, after);
        },
        remove: (widget) => box.remove(widget),
    };
}
