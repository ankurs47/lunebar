// `w.label`: text, as a GtkLabel (widgets.md). Strings, numbers and signals in a children array
// become labels too.

import { boolean, number, text } from '../checks.js';
import { bind_prop } from './bind.js';
import { define } from './blueprint.js';
import { apply_common } from './common.js';
import { COMMON_PROPS } from './common_props.js';
import { fixed, value } from './props.js';
import { Widget } from './widget.js';

/** `w.label(text, { markup, max_chars, wrap, xalign })`; `markup: true` reads text as Pango markup. */
export const label = define({
    type: 'label',
    content: ['text'],
    props: {
        ...COMMON_PROPS,
        text: value(text),
        markup: fixed(boolean),
        max_chars: value(number),
        wrap: value(boolean),
        xalign: value(number),
    },
    build(bp, mount) {
        const widget = new Widget('label', { use_markup: bp.props.markup === true });
        bind_prop(bp, 'text', mount, (v) => widget.set('label', v == null ? '' : String(v)));
        bind_prop(bp, 'max_chars', mount, (v) => limit_width(widget, v));
        bind_prop(bp, 'wrap', mount, (v) => {
            widget.set('wrap', v);
            widget.set('wrap_mode', 'word_char');
        });
        bind_prop(bp, 'xalign', mount, (v) => widget.set('xalign', v));
        apply_common(widget, bp, mount);
        return widget;
    },
});

/**
 * Ellipsizes `widget` past `n` characters; 0 or less lifts the limit.
 *
 * @param {Widget} widget
 * @param {number} n
 */
function limit_width(widget, n) {
    widget.set('max_width_chars', n > 0 ? Math.round(n) : -1);
    widget.set('ellipsize', n > 0 ? 'end' : 'none');
}
