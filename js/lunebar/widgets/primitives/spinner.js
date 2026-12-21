// `w.spinner`: a busy indicator, as a GtkSpinner (widgets.md); it spins unless told otherwise.

import { boolean } from '../../validate/checks.js';
import { bind_props } from '../runtime/bind.js';
import { define } from '../runtime/blueprint.js';
import { apply_common } from '../runtime/common.js';
import { COMMON_PROPS } from '../runtime/common_props.js';
import { value } from '../runtime/props.js';

/** `w.spinner(spinning)`. */
export const spinner = define({
    type: 'spinner',
    content: ['spinning'],
    props: { ...COMMON_PROPS, spinning: value(boolean) },
    build(bp, mount) {
        const widget = mount.widget('spinner', { spinning: true });
        bind_props(widget, bp, mount, { spinning: 'spinning' });
        return apply_common(widget, bp, mount);
    },
});
