// A column that hides while none of its children is visible, as `w.group` does, with an optional
// caption that doesn't count: `w.section`'s body, `w.panel`'s, what `w.define` puts a root in that
// takes no common props (`w.show(available, ...)`), so an unavailable widget takes no room, and,
// laid out as a row, `w.item`'s trailing slot.

import { any, boolean } from '../../validate/checks.js';
import { define } from '../runtime/blueprint.js';
import { ChildVisibility } from '../runtime/child_visibility.js';
import { apply_common } from '../runtime/common.js';
import { COMMON_PROPS } from '../runtime/common_props.js';
import { box_host, build, fill } from '../runtime/mount.js';
import { fixed } from '../runtime/props.js';
import { Range } from '../runtime/range.js';
import { Widget } from '../runtime/widget.js';

/** @type {import('../runtime/props.js').Check} */
const tracker_check = (v) => (v instanceof ChildVisibility ? null : 'a ChildVisibility');

/**
 * `collapsing(children, { caption, horizontal, tracker })`; a column unless `horizontal`.
 * `tracker` is one to track the children with, for a caller that reads `has_visible` too.
 */
export const collapsing = define({
    type: 'column',
    content: ['children'],
    props: {
        ...COMMON_PROPS,
        caption: fixed(any),
        horizontal: fixed(boolean),
        tracker: fixed(tracker_check),
    },
    build(bp, mount) {
        const orientation = bp.props.horizontal === true ? 'horizontal' : 'vertical';
        const widget = mount.widget('box', { orientation, visible: false });
        const shown =
            /** @type {ChildVisibility | undefined} checked by the prop */ (bp.props.tracker) ??
            new ChildVisibility(mount.owner);
        shown.gate(widget);
        const root = apply_common(widget, bp, mount);
        const first = caption_widget(bp.props.caption, mount);
        if (first) widget.place(first, null);
        const host = box_host(widget);
        const after_caption = {
            place: (/** @type {Widget} */ child, /** @type {Widget | null} */ after) =>
                host.place(child, after ?? first),
            remove: host.remove,
        };
        fill(new Range(shown.host(after_caption)), bp.children, mount);
        return root;
    },
});

/**
 * @param {unknown} caption
 * @param {import('../runtime/mount.js').Mount} mount
 */
function caption_widget(caption, mount) {
    if (caption == null) return null;
    return build(
        /** @type {import('../runtime/blueprint.js').Child} the parts give a label */ (caption),
        mount,
    );
}
