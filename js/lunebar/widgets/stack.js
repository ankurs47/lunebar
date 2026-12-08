// `w.stack`: named pages, one shown at a time, as a GtkStack (widgets.md, dropdowns.md
// "Sub-views"). Every page is built with the stack and kept; `page` names the one shown. The stack
// takes the shown page's size, so a dropdown resizes with it.

import { one_of, record_of } from '../checks.js';
import { is_plain_object } from '../config.js';
import { report } from '../report.js';
import { bind_prop, bind_props } from './bind.js';
import { define, is_child } from './blueprint.js';
import { apply_common } from './common.js';
import { COMMON_PROPS } from './common_props.js';
import { build } from './mount.js';
import { fixed, value } from './props.js';
import { error_at } from './site.js';
import { Widget } from './widget.js';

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

/** @type {import('./props.js').Check} */
const pages_check = (v) =>
    is_plain_object(v) && Object.keys(v).length > 0 ? pages(v) : 'an object of pages by name';

const pages = record_of((p) => (is_child(p) ? null : 'a page'), 'an object of pages by name');

/** @type {import('./props.js').Check} */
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
        const widget = new Widget('stack', {
            hhomogeneous: false,
            vhomogeneous: false,
            interpolate_size: true,
        });
        const pages = /** @type {Record<string, import('./blueprint.js').Child>} */ (
            bp.props.pages
        );
        for (const [name, child] of Object.entries(pages)) {
            widget.invoke('add_named', build(child, mount), name);
        }
        bind_props(widget, bp, mount, { transition: 'transition_type' });
        bind_prop(bp, 'page', mount, (v) => {
            if (Object.hasOwn(pages, v)) widget.set('visible_child_name', v);
            else report(error_at(bp.site, `w.stack: no page '${v}'`), 'a prop');
        });
        apply_common(widget, bp, mount);
        return widget;
    },
});
