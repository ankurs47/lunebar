// `w.button`: a clickable area, as a GtkButton (widgets.md): an icon, a label, both, or one child.
import Gtk from 'gi://Gtk?version=4.0';
import { bind_prop } from './bind.js';
import { define } from './blueprint.js';
import { apply_common, COMMON_PROPS } from './common.js';
import { icon_check, show_icon } from './icon.js';
import { build } from './mount.js';
import { text, value } from './props.js';

/** `w.button('label')`, `w.button({ label, icon, on_click })` or `w.button(props, [child])`. */
export const button = define({
    type: 'button',
    main: 'label',
    children: 'one',
    props: { ...COMMON_PROPS, label: value(text), icon: value(icon_check) },
    build(bp, mount) {
        const widget = new Gtk.Button();
        const child = bp.children.length > 0 ? build(bp.children[0], mount) : content(bp, mount);
        if (child) widget.set_child(child);
        apply_common(widget, bp, mount);
        return widget;
    },
});

/**
 * The icon and label, side by side when both are given; null when neither is.
 *
 * @param {import('./blueprint.js').Blueprint} bp
 * @param {import('./mount.js').Mount} mount
 * @returns {Gtk.Widget | null}
 */
function content(bp, mount) {
    const parts = [];
    if ('icon' in bp.props) {
        const image = new Gtk.Image();
        bind_prop(bp, 'icon', mount, (v) => show_icon(image, v));
        parts.push(image);
    }
    if ('label' in bp.props) {
        const label = new Gtk.Label();
        bind_prop(bp, 'label', mount, (v) => label.set_text(v == null ? '' : String(v)));
        parts.push(label);
    }
    if (parts.length < 2) return parts[0] ?? null;
    const row = new Gtk.Box();
    for (const p of parts) row.append(p);
    return row;
}
