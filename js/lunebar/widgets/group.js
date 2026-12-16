// `w.group`: a row CSS draws as one pill around several widgets (config.md, "Sections and
// groups"). Placed in a section, or in a group that is, its children are modules and it isn't one
// itself; anywhere else (in a module, in a dropdown) it is a plain row. It hides while none of its
// children is visible.

import { number } from '../checks.js';
import { bind_prop, bind_props } from './bind.js';
import { Blueprint, define } from './blueprint.js';
import { mark_own_spacing } from './box.js';
import { apply_common } from './common.js';
import { COMMON_PROPS } from './common_props.js';
import { box_host, fill } from './mount.js';
import { value } from './props.js';
import { Range } from './range.js';
import { Widget } from './widget.js';

/** A group's children, which become modules once the group is a section's or a bar group's. */
class Modules {
    on = false;
    /** @type {Set<Widget>} */
    children = new Set();

    /** @param {Widget} child */
    add(child) {
        this.children.add(child);
        if (this.on) mark_module(child);
    }

    mark_all() {
        this.on = true;
        for (const child of this.children) mark_module(child);
    }
}

/** @type {WeakMap<Widget, Modules>} */
const groups = new WeakMap();

/**
 * Makes `widget` a module, or, for a group, its children.
 *
 * @param {Widget} widget
 */
function mark_module(widget) {
    const modules = groups.get(widget);
    if (modules) modules.mark_all();
    else widget.add_class('module');
}

/**
 * Where a section's children go: each is a module, a group's children in its place.
 *
 * @param {Widget} box
 * @returns {import('./range.js').Host}
 */
export function module_host(box) {
    const host = box_host(box);
    return {
        place: (widget, after) => {
            mark_module(widget);
            host.place(widget, after);
        },
        remove: (widget) => host.remove(widget),
    };
}

/**
 * Where a group's children go: tracked for its visibility, and modules once it is on the bar.
 *
 * @param {Widget} box
 * @param {Modules} modules
 * @param {Visibility} shown
 * @returns {import('./range.js').Host}
 */
function group_host(box, modules, shown) {
    const host = box_host(box);
    return {
        place: (widget, after) => {
            modules.add(widget);
            host.place(widget, after);
            shown.track(widget);
        },
        remove: (widget) => {
            shown.untrack(widget);
            modules.children.delete(widget);
            host.remove(widget);
        },
    };
}

/** `w.group(children, { spacing })`. */
export const group = define({
    type: 'group',
    content: ['children'],
    props: { ...COMMON_PROPS, spacing: value(number) },
    build(bp, mount) {
        const widget = new Widget('box', { visible: false });
        widget.add_class('group');
        mark_own_spacing(widget, bp);
        const modules = new Modules();
        groups.set(widget, modules);
        bind_props(widget, bp, mount, { spacing: 'spacing' });
        const shown = new Visibility(widget, mount.owner);
        // `visible` combines with whether any child is: applied here, not by apply_common.
        const { visible: _, ...rest } = bp.props;
        apply_common(widget, new Blueprint(bp.primitive, rest, bp.children, bp.site), mount);
        bind_prop(bp, 'visible', mount, (v) => shown.set_wanted(v));
        fill(new Range(group_host(widget, modules, shown)), bp.children, mount);
        return widget;
    },
});

/** Shows a group while it's wanted and at least one of its children is visible. */
export class Visibility {
    wanted = true;
    /** @type {Map<Widget, () => void>} each child's `notify::visible` listener, by child */
    listeners = new Map();

    /**
     * @param {Widget} box
     * @param {import('../owner.js').Owner} owner the box's mount owner: listeners live as long
     *   as it, not as long as whatever effect placed the child (a `w.each` update clears its own).
     */
    constructor(box, owner) {
        this.box = box;
        this.owner = owner;
    }

    /** @param {boolean} wanted */
    set_wanted(wanted) {
        this.wanted = wanted;
        this.update();
    }

    /** @param {Widget} child */
    track = (child) => {
        if (!this.listeners.has(child)) {
            this.listeners.set(
                child,
                this.owner.run(() => child.on('notify::visible', () => this.update())),
            );
        }
        this.update();
    };

    /** @param {Widget} child */
    untrack = (child) => {
        this.listeners.get(child)?.();
        this.listeners.delete(child);
        this.update();
    };

    update() {
        const any = [...this.listeners.keys()].some((c) => c.get('visible'));
        this.box.set('visible', this.wanted && any);
    }
}
