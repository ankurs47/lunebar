// `w.separator`: a thin line between items, as a GtkSeparator (widgets.md). A horizontal line by
// default, as GTK's; `orientation: 'vertical'` between the items of a row.

import { orientation } from '../../validate/checks.js';
import { bind_props } from '../runtime/bind.js';
import { define } from '../runtime/blueprint.js';
import { apply_common } from '../runtime/common.js';
import { COMMON_PROPS } from '../runtime/common_props.js';
import { value } from '../runtime/props.js';

/** `w.separator({ orientation })`. */
export const separator = define({
    type: 'separator',
    content: [],
    props: { ...COMMON_PROPS, orientation: value(orientation) },
    build(bp, mount) {
        const widget = mount.widget('separator');
        bind_props(widget, bp, mount, { orientation: 'orientation' });
        return apply_common(widget, bp, mount);
    },
});
