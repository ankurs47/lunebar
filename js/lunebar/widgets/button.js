// `w.button`: a clickable area, as a GtkButton (widgets.md). Its content is a child, or several
// side by side: `w.button('Go', { on_click })`, `w.button([w.icon(name), 'Go'], { on_click })`.
// It needs a primary click action, `on_click` or a dropdown the left button opens; a middle or
// right click alone goes on a `w.row` or `w.column`. Without a variant it looks ghost (base.css,
// `.default_variant`).
import { define } from './blueprint.js';
import { apply_common } from './common.js';
import { COMMON_PROPS } from './common_props.js';
import { check_confirm, confirmation } from './confirm.js';
import { as_spec } from './dropdown.js';
import { box_of, build } from './mount.js';
import { fixed } from './props.js';
import { Widget } from './widget.js';

/** The props of a control: the common ones and `confirm`. */
export const CONTROL_PROPS = { ...COMMON_PROPS, confirm: fixed(check_confirm) };

/**
 * A control's `check`: a primary click action, and `confirm` only on an `on_click` that runs (a
 * dropdown the left button opens replaces it).
 *
 * @param {Record<string, unknown>} props
 * @returns {string | null}
 */
export function check_control(props) {
    const opens = as_spec(props.dropdown)?.options.button === 'left';
    if (!('on_click' in props) && !opens) {
        return 'give on_click, or a dropdown the left button opens; a middle or right click alone goes on a w.row or w.column';
    }
    if ('confirm' in props && (opens || !('on_click' in props))) {
        return "'confirm' needs on_click, and no dropdown on the left button";
    }
    return null;
}

/**
 * A GtkButton of class `button` (and `classes`) holding `content`, armed by `confirm` when given,
 * with the common props applied.
 *
 * @param {Widget | null} content
 * @param {import('./blueprint.js').Blueprint} bp
 * @param {import('./mount.js').Mount} mount
 * @param {string[]} [classes]
 */
export function control(content, bp, mount, classes = []) {
    const widget = new Widget('button');
    // The stable component class, alongside GTK's `button` node name: a rule targeting
    // `.button` survives however a button is made.
    widget.add_class('button', ...classes);
    if (!('variant' in bp.props)) widget.add_class('default_variant');
    if (!('confirm' in bp.props)) {
        if (content) widget.set('child', content);
        return apply_common(widget, bp, mount);
    }
    return apply_common(widget, bp, mount, confirmation(widget, content, bp, mount));
}

const BUTTON = /** @type {const} */ ({
    type: 'button',
    content: ['children'],
    props: CONTROL_PROPS,
    /**
     * @param {import('./blueprint.js').Blueprint} bp
     * @param {import('./mount.js').Mount} mount
     */
    build(bp, mount) {
        const [only, ...more] = bp.children;
        if (only === undefined) return control(null, bp, mount);
        return control(
            more.length > 0 ? box_of(bp.children, mount) : build(only, mount),
            bp,
            mount,
        );
    },
});

/** `w.button(content, { on_click })`. */
export const button = define({ ...BUTTON, check: check_control });

/**
 * A button that may have no action, for the parts that render one either way: `w.item`,
 * `w.level` and `w.message`, until they render a box without `on_click` (#312).
 */
export const any_button = define(BUTTON);
