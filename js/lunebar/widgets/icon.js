// `w.icon`: an icon, as a GtkImage (widgets.md): a `bar.icon` reference (a named icon, an app's,
// a glyph) or a theme icon name, resolved through the config's `icons` settings (icons.md). Its
// size is CSS (`-gtk-icon-size`); a glyph draws in the same image, so it sizes and colours alike.
import { host } from '../host.js';
import { IconRef, resolve } from '../icons/icon.js';
import { report } from '../report.js';
import { bind_prop } from './bind.js';
import { define } from './blueprint.js';
import { apply_common } from './common.js';
import { COMMON_PROPS } from './common_props.js';
import { value } from './props.js';
import { error_at } from './site.js';
import { Widget } from './widget.js';

/** @type {import('./props.js').Check} */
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
        const widget = new Widget('image');
        bind_prop(bp, 'icon', mount, (v) => {
            try {
                show_icon(widget, v);
            } catch (e) {
                report(error_at(bp.site, e instanceof Error ? e.message : String(e)), 'a prop');
            }
        });
        apply_common(widget, bp, mount);
        return widget;
    },
});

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
