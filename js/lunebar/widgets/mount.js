// Building blueprints (api.md, "Widget syntax"): each mount (a bar on an output, a dropdown open, a
// `w.each` row) builds them into fresh GTK widgets with a `Mount`, which carries the context
// components get and the owner everything built belongs to.
import { Owner } from '../owner.js';
import { report } from '../report.js';
import { is_thenable } from '../signal.js';
import { call } from '../task.js';
import { Blueprint, is_child } from './blueprint.js';
import { label } from './label.js';
import { Range } from './range.js';
import { Widget } from './widget.js';

/**
 * What a component function is called with: the output and the bar it's built for.
 *
 * @typedef {{ output: import('../outputs.js').Output, bar: string }} Context
 */

export class Mount {
    /**
     * @param {{ output?: import('../outputs.js').Output | null, bar?: string | null,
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
     * What components are called with: `{ output, bar }`.
     *
     * @returns {Context}
     */
    get context() {
        return /** @type {Context} */ ({ output: this.output, bar: this.bar });
    }

    /** @param {Owner} owner */
    with_owner(owner) {
        return new Mount({ output: this.output, bar: this.bar, position: this.position, owner });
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
    if (!(child instanceof Blueprint) && typeof child !== 'function') {
        return build(label(child), mount);
    }
    if (child instanceof Blueprint && !child.primitive.structure) {
        return mount.owner.run(() => child.primitive.build(child, mount));
    }
    const column = mount.owner.run(() => new Widget('box', { orientation: 'vertical' }));
    fill(new Range(box_host(column)), [child], mount);
    return column;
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
 * @param {Widget} box
 * @returns {import('./range.js').Host}
 */
export function box_host(box) {
    return {
        place: (widget, after) => box.place(widget, after),
        remove: (widget) => box.remove(widget),
    };
}
