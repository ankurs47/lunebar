// `w.spinner`: a busy indicator, as a GtkSpinner (widgets.md); it spins unless told otherwise.

import { boolean } from '../checks.js';
import { bind_prop } from './bind.js';
import { define } from './blueprint.js';
import { apply_common } from './common.js';
import { COMMON_PROPS } from './common_props.js';
import { value } from './props.js';
import { Widget } from './widget.js';

/** `w.spinner(spinning)`. */
export const spinner = define({
    type: 'spinner',
    content: ['spinning'],
    props: { ...COMMON_PROPS, spinning: value(boolean) },
    build(bp, mount) {
        const widget = new Widget('spinner', { spinning: true });
        bind_prop(bp, 'spinning', mount, (v) => widget.set('spinning', v));
        apply_common(widget, bp, mount);
        return widget;
    },
});
