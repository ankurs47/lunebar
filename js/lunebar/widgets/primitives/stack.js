// `w.stack`: named pages, one shown at a time, as a GtkStack (widgets.md, dropdowns.md
// "Sub-views"). Every page is built with the stack and kept; `page` names the one shown. The stack
// takes the shown page's size, so a dropdown resizes with it.

import { report_at } from '../../core/site.js';
import { is_plain_object } from '../../core/util.js';
import { one_of, record_of } from '../../validate/checks.js';
import { bind_prop, bind_props } from '../runtime/bind.js';
import { define, is_child } from '../runtime/blueprint.js';
import { apply_common } from '../runtime/common.js';
import { COMMON_PROPS } from '../runtime/common_props.js';
import { build } from '../runtime/mount.js';
import { fixed, value } from '../runtime/props.js';

const TRANSITIONS = [
    'none',
    'crossfade',
    'slide_right',
    'slide_left',
    'slide_up',
    'slide_down',
    'slide_left_right',
    'slide_up_down',
    'over_up',
    'over_down',
    'over_left',
    'over_right',
    'under_up',
    'under_down',
    'under_left',
    'under_right',
    'over_up_down',
    'over_down_up',
    'over_left_right',
    'over_right_left',
    'rotate_left',
    'rotate_right',
    'rotate_left_right',
];

/** @type {import('../runtime/props.js').Check} */
const pages_check = (v) =>
    is_plain_object(v) && Object.keys(v).length > 0 ? pages(v) : 'an object of pages by name';

const pages = record_of((p) => (is_child(p) ? null : 'a page'), 'an object of pages by name');

/** @type {import('../runtime/props.js').Check} */
const page_check = (v) => (typeof v === 'string' ? null : 'a page name');

/** `w.stack(page, { name: widget }, { transition })`. */
export const stack = define({
    type: 'stack',
    content: ['page', 'pages'],
    required: ['pages'],
    props: {
        ...COMMON_PROPS,
        page: value(page_check),
        pages: fixed(pages_check),
        transition: value(one_of(...TRANSITIONS)),
    },
    build(bp, mount) {
        const widget = mount.widget('stack', {
            hhomogeneous: false,
            vhomogeneous: false,
            interpolate_size: true,
        });
        const pages = /** @type {Record<string, import('../runtime/blueprint.js').Child>} */ (
            bp.props.pages
        );
        for (const [name, child] of Object.entries(pages)) {
            widget.invoke('add_named', build(child, mount), name);
        }
        bind_props(widget, bp, mount, { transition: 'transition_type' });
        bind_prop(bp, 'page', mount, (v) => {
            if (Object.hasOwn(pages, v)) widget.set('visible_child_name', v);
            else report_at(bp.site, `w.stack: no page '${v}'`, 'a prop');
        });
        return apply_common(widget, bp, mount);
    },
});
