// `w.group`: a row CSS draws as one pill around several widgets (config.md, "Sections and
// groups"). Its children are modules, as a section's are, and it isn't one itself; it hides while
// none of its children is visible.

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

/** @type {WeakSet<Widget>} */
const groups = new WeakSet();

/**
 * Where a section's or a group's children go: on the bar each gets `.module`, except groups, whose
 * own children are the modules; in a dropdown, which has no modules, none does.
 *
 * @param {Widget} box
 * @param {(widget: Widget) => void} [on_place] also called for each widget placed
 * @param {(widget: Widget) => void} [on_remove]
 * @param {boolean} [on_bar]
 * @returns {import('./range.js').Host}
 */
export function module_host(box, on_place = () => {}, on_remove = () => {}, on_bar = true) {
    const host = box_host(box);
    return {
        place: (widget, after) => {
            if (on_bar && !groups.has(widget)) widget.add_class('module');
            host.place(widget, after);
            on_place(widget);
        },
        remove: (widget) => {
            on_remove(widget);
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
        groups.add(widget);
        bind_props(widget, bp, mount, { spacing: 'spacing' });
        const shown = new Visibility(widget, mount.owner);
        // `visible` combines with whether any child is: applied here, not by apply_common.
        const { visible: _, ...rest } = bp.props;
        apply_common(widget, new Blueprint(bp.primitive, rest, bp.children, bp.site), mount);
        bind_prop(bp, 'visible', mount, (v) => shown.set_wanted(v));
        const on_bar = mount.dropdown === null;
        fill(
            new Range(module_host(widget, shown.track, shown.untrack, on_bar)),
            bp.children,
            mount,
        );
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
