// `w.group`: a row CSS draws as one pill around several widgets (config.md, "Sections and
// groups"). Its children are modules, as a section's are, and it isn't one itself; it hides while
// none of its children is visible.
import Gtk from 'gi://Gtk?version=4.0';
import { bind_prop } from './bind.js';
import { Blueprint, define } from './blueprint.js';
import { apply_common, COMMON_PROPS } from './common.js';
import { box_host, fill } from './mount.js';
import { number, value } from './props.js';
import { Range } from './range.js';

/** @type {WeakSet<Gtk.Widget>} */
const groups = new WeakSet();

/**
 * Where a section's or a group's children go: each gets `.module`, except groups, whose own
 * children are the modules.
 *
 * @param {Gtk.Box} box
 * @param {(widget: Gtk.Widget) => void} [on_place] also called for each widget placed
 * @param {(widget: Gtk.Widget) => void} [on_remove]
 * @returns {import('./range.js').Host}
 */
export function module_host(box, on_place = () => {}, on_remove = () => {}) {
    const host = box_host(box);
    return {
        place: (widget, after) => {
            if (!groups.has(widget)) widget.add_css_class('module');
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
        const widget = new Gtk.Box({ css_classes: ['group'], visible: false });
        groups.add(widget);
        bind_prop(bp, 'spacing', mount, (v) => widget.set_spacing(v));
        const shown = new Visibility(widget);
        // `visible` combines with whether any child is: applied here, not by apply_common.
        const { visible: _, ...rest } = bp.props;
        apply_common(widget, new Blueprint(bp.primitive, rest, bp.children, bp.site), mount);
        bind_prop(bp, 'visible', mount, (v) => shown.set_wanted(v));
        fill(new Range(module_host(widget, shown.track, shown.untrack)), bp.children, mount);
        return widget;
    },
});

/** Shows a group while it's wanted and at least one of its children is visible. */
class Visibility {
    wanted = true;
    /** @type {Map<Gtk.Widget, number>} */
    handlers = new Map();

    /** @param {Gtk.Box} box */
    constructor(box) {
        this.box = box;
    }

    /** @param {boolean} wanted */
    set_wanted(wanted) {
        this.wanted = wanted;
        this.update();
    }

    /** @param {Gtk.Widget} child */
    track = (child) => {
        if (!this.handlers.has(child)) {
            this.handlers.set(
                child,
                child.connect('notify::visible', () => this.update()),
            );
        }
        this.update();
    };

    /** @param {Gtk.Widget} child */
    untrack = (child) => {
        const id = this.handlers.get(child);
        if (id !== undefined) child.disconnect(id);
        this.handlers.delete(child);
        this.update();
    };

    update() {
        const any = [...this.handlers.keys()].some((c) => c.get_visible());
        this.box.set_visible(this.wanted && any);
    }
}
