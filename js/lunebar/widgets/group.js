// `w.group`: a row CSS draws as one pill around several widgets (config.md, "Sections and
// groups"). Placed in a section, or in a group that is, its children are modules and it isn't one
// itself; anywhere else (in a module, in a dropdown) it is a plain row. It hides while none of its
// children is visible.

import { Blueprint, define } from './blueprint.js';
import { ChildVisibility } from './child_visibility.js';
import { apply_common } from './common.js';
import { COMMON_PROPS } from './common_props.js';
import { bind_gap, gap_prop } from './gap.js';
import { box_host, fill } from './mount.js';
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
 * Where a group's children go: modules once it is on the bar.
 *
 * @param {Widget} box
 * @param {Modules} modules
 * @returns {import('./range.js').Host}
 */
function group_host(box, modules) {
    const host = box_host(box);
    return {
        place: (widget, after) => {
            modules.add(widget);
            host.place(widget, after);
        },
        remove: (widget) => {
            modules.children.delete(widget);
            host.remove(widget);
        },
    };
}

/** `w.group(children, { gap })`. */
export const group = define({
    type: 'group',
    content: ['children'],
    props: { ...COMMON_PROPS, gap: gap_prop },
    build(bp, mount) {
        const widget = mount.widget('box', { visible: false });
        widget.add_class('group');
        bind_gap(widget, bp, mount);
        const modules = new Modules();
        groups.set(widget, modules);
        const shown = new ChildVisibility(mount.owner);
        // `visible` combines with whether any child is: applied here, not by apply_common.
        const { visible: _, ...rest } = bp.props;
        apply_common(widget, new Blueprint(bp.primitive, rest, bp.children, bp.site), mount);
        fill(new Range(shown.host(group_host(widget, modules))), bp.children, mount);
        shown.show_while(widget, bp, mount);
        return widget;
    },
});
