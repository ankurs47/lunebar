// `w.separator`: a thin line between items, as a GtkSeparator (widgets.md). A horizontal line by
// default, as GTK's; `orientation: 'vertical'` between the items of a row.

import { orientation } from '../checks.js';
import { bind_prop } from './bind.js';
import { define } from './blueprint.js';
import { apply_common } from './common.js';
import { COMMON_PROPS } from './common_props.js';
import { value } from './props.js';
import { Widget } from './widget.js';

/** `w.separator({ orientation })`. */
export const separator = define({
    type: 'separator',
    content: [],
    props: { ...COMMON_PROPS, orientation: value(orientation) },
    build(bp, mount) {
        const widget = new Widget('separator');
        bind_prop(bp, 'orientation', mount, (v) => widget.set('orientation', v));
        apply_common(widget, bp, mount);
        return widget;
    },
});
