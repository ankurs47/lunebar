// `w.scroll`: one child, with a scrollbar once it grows past `max_height` (or `max_width` with
// `horizontal`), as a GtkScrolledWindow (widgets.md). Until then it takes the child's size.

import { boolean, number } from '../../validate/checks.js';
import { bind_prop } from '../runtime/bind.js';
import { define } from '../runtime/blueprint.js';
import { apply_common } from '../runtime/common.js';
import { COMMON_PROPS } from '../runtime/common_props.js';
import { set_child } from '../runtime/mount.js';
import { value } from '../runtime/props.js';
import { gtk_limit, SCROLLS_PAST_LIMIT } from '../runtime/widget.js';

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
        const widget = mount.widget('scroll', SCROLLS_PAST_LIMIT);
        bind_prop(bp, 'horizontal', mount, (v) => {
            widget.set('hscrollbar_policy', v ? 'automatic' : 'never');
            widget.set('vscrollbar_policy', v ? 'never' : 'automatic');
        });
        bind_prop(bp, 'max_height', mount, (v) => widget.set('max_content_height', gtk_limit(v)));
        bind_prop(bp, 'max_width', mount, (v) => widget.set('max_content_width', gtk_limit(v)));
        set_child(widget, bp, mount);
        return apply_common(widget, bp, mount);
    },
});
