// `w.icon`: an icon, as a GtkImage (widgets.md). For now a theme icon name; the embedded set,
// `bar.icon` references, app icons and glyphs come with #92 (icons.md). Its size is CSS
// (`-gtk-icon-size`).
import { bind_prop } from './bind.js';
import { define } from './blueprint.js';
import { apply_common } from './common.js';
import { COMMON_PROPS } from './common_props.js';
import { value } from './props.js';
import { Widget } from './widget.js';

/** @type {import('./props.js').Check} */
export const icon_check = (v) => (v == null || typeof v === 'string' ? null : 'an icon name');

/** `w.icon('printer-symbolic', options)`. */
export const icon = define({
    type: 'icon',
    content: ['icon'],
    props: { ...COMMON_PROPS, icon: value(icon_check) },
    build(bp, mount) {
        const widget = new Widget('image');
        bind_prop(bp, 'icon', mount, (v) => show_icon(widget, v));
        apply_common(widget, bp, mount);
        return widget;
    },
});

/**
 * @param {Widget} image
 * @param {string | null} v a theme icon name, or null for none
 */
export function show_icon(image, v) {
    image.set('icon_name', v || null);
}
