// `w.scroll`: one child, with a scrollbar once it grows past `max_height` (or `max_width` with
// `horizontal`), as a GtkScrolledWindow (widgets.md). Until then it takes the child's size.

import { boolean, number } from '../checks.js';
import { bind_prop } from './bind.js';
import { define } from './blueprint.js';
import { apply_common } from './common.js';
import { COMMON_PROPS } from './common_props.js';
import { build, single } from './mount.js';
import { value } from './props.js';
import { Widget } from './widget.js';

/** `w.scroll(child, { max_height, max_width, horizontal })`; vertical by default. */
export const scroll = define({
    type: 'scroll',
    content: ['children'],
    props: {
        ...COMMON_PROPS,
        max_height: value(number),
        max_width: value(number),
        horizontal: value(boolean),
    },
    build(bp, mount) {
        const widget = new Widget('scroll', {
            hscrollbar_policy: 'never',
            propagate_natural_width: true,
            propagate_natural_height: true,
        });
        bind_prop(bp, 'horizontal', mount, (v) => {
            widget.set('hscrollbar_policy', v ? 'automatic' : 'never');
            widget.set('vscrollbar_policy', v ? 'never' : 'automatic');
        });
        // -1 lifts the limit.
        const limit = (/** @type {number} */ v) => (v > 0 ? Math.round(v) : -1);
        bind_prop(bp, 'max_height', mount, (v) => widget.set('max_content_height', limit(v)));
        bind_prop(bp, 'max_width', mount, (v) => widget.set('max_content_width', limit(v)));
        if (bp.children.length > 0) widget.set('child', build(single(bp), mount));
        apply_common(widget, bp, mount);
        return widget;
    },
});
