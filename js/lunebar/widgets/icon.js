// `w.icon`: an icon, as a GtkImage (widgets.md). For now a theme icon name or a Gio.Icon; the
// embedded set, `bar.icon` references, app icons and glyphs come with #92 (icons.md). Its size is
// CSS (`-gtk-icon-size`).
import Gio from 'gi://Gio';
import Gtk from 'gi://Gtk?version=4.0';
import { bind_prop } from './bind.js';
import { define } from './blueprint.js';
import { apply_common, COMMON_PROPS } from './common.js';
import { value } from './props.js';

/** @type {import('./props.js').Check} */
export const icon_check = (v) =>
    v == null || typeof v === 'string' || v instanceof Gio.Icon
        ? null
        : 'an icon name or a Gio.Icon';

/** `w.icon('printer-symbolic')` or `w.icon({ icon })`. */
export const icon = define({
    type: 'icon',
    main: 'icon',
    children: 'none',
    props: { ...COMMON_PROPS, icon: value(icon_check) },
    build(bp, mount) {
        const widget = new Gtk.Image();
        bind_prop(bp, 'icon', mount, (v) => show_icon(widget, v));
        apply_common(widget, bp, mount);
        return widget;
    },
});

/**
 * @param {Gtk.Image} image
 * @param {string | Gio.Icon | null} v a theme icon name, a Gio.Icon, or null for none
 */
export function show_icon(image, v) {
    if (v instanceof Gio.Icon) image.set_from_gicon(v);
    else image.set_from_icon_name(v || null);
}
