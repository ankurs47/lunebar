// `w.label` and `w.text`: text as a GtkLabel (widgets.md). Strings, numbers and signals in a
// children array become labels too. `w.text` takes `role`, adding one of the role classes the
// text primitives style (`.title`, `.caption`, ...); the shorthands fix it.

import { State } from '../../reactive/signal.js';
import { boolean, number, text } from '../../validate/checks.js';
import { bind_prop, bind_props } from '../runtime/bind.js';
import { Blueprint, define } from '../runtime/blueprint.js';
import { apply_common } from '../runtime/common.js';
import { COMMON_PROPS } from '../runtime/common_props.js';
import { register_leaf_builders } from '../runtime/mount.js';
import { fixed, is_dynamic, value } from '../runtime/props.js';
import { gtk_limit, Widget } from '../runtime/widget.js';

/** The text props `w.label` and `w.text` share, besides the common props. */
export const TEXT_PROPS = {
    text: value(text),
    markup: fixed(boolean),
    max_chars: value(number),
    min_chars: value(number),
    wrap: value(boolean),
    xalign: value(number),
};

/**
 * Builds the GtkLabel for `w.label` and `w.text`; `classes` (a text role) are added first.
 *
 * @param {import('../runtime/blueprint.js').Blueprint} bp
 * @param {import('../runtime/mount.js').Mount} mount
 * @param {string[]} [classes]
 * @returns {Widget}
 */
export function build_label(bp, mount, classes = []) {
    const widget = mount.widget('label', { use_markup: bp.props.markup === true });
    widget.add_class(...classes);
    // Only reactive text needs a signal for the visibility; static text decides it once.
    const has_text = 'visible' in bp.props || !is_dynamic(bp.props.text) ? null : new State(false);
    bind_prop(bp, 'text', mount, (v) => {
        widget.set('label', v == null ? '' : String(v));
        has_text?.set(v != null);
    });
    bind_prop(bp, 'max_chars', mount, (v) => limit_width(widget, v));
    bind_prop(bp, 'min_chars', mount, (v) => widget.set('width_chars', gtk_limit(v)));
    bind_prop(bp, 'wrap', mount, (v) => {
        widget.set('wrap', v);
        widget.set('wrap_mode', 'word_char');
    });
    bind_props(widget, bp, mount, { xalign: 'xalign' });
    return apply_common(widget, visible_with_text(bp, has_text), mount);
}

/**
 * No text (`null` or `undefined`, from a value or a signal, or none given) hides the label, so it
 * leaves no gap, unless `visible` is given; `''` stays shown, a deliberate spacer. It is the
 * `visible` prop, so an anchor stays shown while its dropdown is open.
 *
 * @param {Blueprint} bp
 * @param {State | null} has_text set by the text binding of reactive text; null otherwise
 */
function visible_with_text(bp, has_text) {
    if ('visible' in bp.props) return bp;
    if (!has_text && bp.props.text != null) return bp;
    const visible = has_text ?? false;
    return bp.with_props({ ...bp.props, visible });
}

/** `w.label(text, { markup, max_chars, wrap, xalign })`; `markup: true` reads text as Pango markup. */
export const label = define({
    type: 'label',
    content: ['text'],
    props: { ...COMMON_PROPS, ...TEXT_PROPS },
    build: (bp, mount) => build_label(bp, mount),
});

/**
 * Ellipsizes `widget` past `n` characters; 0 or less lifts the limit.
 *
 * @param {Widget} widget
 * @param {number} n
 */
function limit_width(widget, n) {
    widget.set('max_width_chars', gtk_limit(n));
    widget.set('ellipsize', n > 0 ? 'end' : 'none');
}

register_leaf_builders({ label });
