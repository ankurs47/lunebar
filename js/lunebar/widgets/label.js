// `w.label`: text, as a GtkLabel (widgets.md). Strings, numbers and signals in a children array
// become labels too.
import Gtk from 'gi://Gtk?version=4.0';
import Pango from 'gi://Pango';
import { bind_prop } from './bind.js';
import { define } from './blueprint.js';
import { apply_common, COMMON_PROPS } from './common.js';
import { boolean, fixed, number, text, value } from './props.js';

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
        const widget = new Gtk.Label({ use_markup: bp.props.markup === true });
        bind_prop(bp, 'text', mount, (v) => widget.set_label(v == null ? '' : String(v)));
        bind_prop(bp, 'max_chars', mount, (v) => limit_width(widget, v));
        bind_prop(bp, 'wrap', mount, (v) => {
            widget.set_wrap(v);
            widget.set_wrap_mode(Pango.WrapMode.WORD_CHAR);
        });
        bind_prop(bp, 'xalign', mount, (v) => widget.set_xalign(v));
        apply_common(widget, bp, mount);
        return widget;
    },
});

/**
 * Ellipsizes `widget` past `n` characters; 0 or less lifts the limit.
 *
 * @param {Gtk.Label} widget
 * @param {number} n
 */
function limit_width(widget, n) {
    widget.set_max_width_chars(n > 0 ? n : -1);
    widget.set_ellipsize(n > 0 ? Pango.EllipsizeMode.END : Pango.EllipsizeMode.NONE);
}
