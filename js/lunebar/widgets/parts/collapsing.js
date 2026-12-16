// A column that hides while none of its children is visible, as `w.group` does, with an optional
// caption that doesn't count: `w.section`'s body, what `w.define` puts a root in that takes no
// common props (`w.show(available, ...)`), so an unavailable widget takes no room, and, laid out
// as a row, `w.item`'s trailing slot.

import { any, boolean } from '../../checks.js';
import { bind_prop } from '../bind.js';
import { Blueprint, define } from '../blueprint.js';
import { apply_common } from '../common.js';
import { COMMON_PROPS } from '../common_props.js';
import { Visibility } from '../group.js';
import { build, fill } from '../mount.js';
import { fixed } from '../props.js';
import { Range } from '../range.js';
import { Widget } from '../widget.js';

/** `collapsing(children, { caption, horizontal })`; a column unless `horizontal`. */
export const collapsing = define({
    type: 'column',
    content: ['children'],
    props: { ...COMMON_PROPS, caption: fixed(any), horizontal: fixed(boolean) },
    build(bp, mount) {
        const orientation = bp.props.horizontal === true ? 'horizontal' : 'vertical';
        const widget = new Widget('box', { orientation, visible: false });
        const shown = new Visibility(widget, mount.owner);
        // `visible` combines with whether any child is: applied here, not by apply_common.
        const { visible: _, caption, horizontal: __, ...rest } = bp.props;
        apply_common(widget, new Blueprint(bp.primitive, rest, bp.children, bp.site), mount);
        bind_prop(bp, 'visible', mount, (v) => shown.set_wanted(v));
        const first =
            caption == null
                ? null
                : build(
                      /** @type {import('../blueprint.js').Child} the parts give a label */ (
                          caption
                      ),
                      mount,
                  );
        if (first) widget.place(first, null);
        /** @type {import('../range.js').Host} */
        const host = {
            place: (child, after) => {
                widget.place(child, after ?? first);
                shown.track(child);
            },
            remove: (child) => {
                shown.untrack(child);
                widget.remove(child);
            },
        };
        fill(new Range(host), bp.children, mount);
        return widget;
    },
});
