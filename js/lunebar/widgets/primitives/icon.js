// `w.icon`: an icon, as a GtkImage (widgets.md): a `bar.icon` reference (a named icon, an app's,
// a glyph) or a theme icon name, resolved through the config's `icons` settings (icons.md). Its
// size is CSS (`-gtk-icon-size`); a glyph draws in the same image, so it sizes and colours alike.
import { host } from '../../core/host.js';
import { message_of } from '../../core/report.js';
import { report_at } from '../../core/site.js';
import { IconRef, resolve } from '../../icons/icon.js';
import { bind_prop } from '../runtime/bind.js';
import { define } from '../runtime/blueprint.js';
import { apply_common } from '../runtime/common.js';
import { COMMON_PROPS } from '../runtime/common_props.js';
import { register_leaf_builders } from '../runtime/mount.js';
import { value } from '../runtime/props.js';
import { Widget } from '../runtime/widget.js';

/** @type {import('../runtime/props.js').Check<IconRef | string | null>} */
export const icon_check = (v) =>
    v == null || typeof v === 'string' || v instanceof IconRef
        ? null
        : 'a bar.icon reference or an icon name';

/** `w.icon(bar.icon.cpu, options)`, `w.icon('printer-symbolic')`. */
export const icon = define({
    type: 'icon',
    content: ['icon'],
    props: { ...COMMON_PROPS, icon: value(icon_check) },
    build(bp, mount) {
        return apply_common(icon_image(bp, mount), bp, mount);
    },
});

/**
 * A GtkImage showing `bp`'s `icon` prop, a bad one reported at the blueprint's call.
 *
 * @param {import('../runtime/blueprint.js').Blueprint} bp
 * @param {import('../runtime/mount.js').Mount} mount
 */
export function icon_image(bp, mount) {
    const widget = mount.widget('image');
    bind_prop(bp, 'icon', mount, (v) => {
        try {
            show_icon(widget, v);
        } catch (e) {
            report_at(bp.site, message_of(e), 'a prop');
        }
    });
    return widget;
}

/**
 * Shows `v` in `image`; throws for an unknown `bar.icon` name.
 *
 * @param {Widget} image
 * @param {unknown} v checked by `icon_check`
 */
export function show_icon(image, v) {
    const { kind, value } = resolve(v);
    host.show_icon(image.id, kind, value);
}

register_leaf_builders({ icon });
