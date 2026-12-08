// `w.image`: a picture scaled to fit, as a GtkPicture (widgets.md). `src` is a path (relative to the
// config folder) or a `file://` URI. `https://` sources wait for bar.http (#94).

import { one_of } from '../checks.js';
import { info, resolve } from '../paths.js';
import { bind_prop, bind_props } from './bind.js';
import { define } from './blueprint.js';
import { apply_common } from './common.js';
import { COMMON_PROPS } from './common_props.js';
import { value } from './props.js';
import { Widget } from './widget.js';

const FITS = ['contain', 'cover', 'fill', 'scale_down'];

/** @type {import('./props.js').Check} */
const src_check = (v) => {
    if (v == null) return null;
    if (typeof v !== 'string') return 'a path or a URI';
    return /^https?:/.test(v)
        ? "a path or a file:// URI (http and https aren't supported yet)"
        : null;
};

/** `w.image('cover.png', { fit })`. */
export const image = define({
    type: 'image',
    content: ['src'],
    props: {
        ...COMMON_PROPS,
        src: value(src_check),
        fit: value(one_of(...FITS)),
    },
    build(bp, mount) {
        // Clipped to the CSS border-radius, since GTK CSS has no `overflow`.
        const widget = new Widget('picture', { overflow: 'hidden' });
        bind_prop(bp, 'src', mount, (v) => {
            if (v == null || v === '') widget.set('paintable', null);
            else widget.set('file', file_of(v));
        });
        bind_props(widget, bp, mount, { fit: 'content_fit' });
        apply_common(widget, bp, mount);
        return widget;
    },
});

/**
 * The file a `src` string names: a URI as it is, or a path relative to the config folder.
 *
 * @param {string} src
 */
export function file_of(src) {
    if (/^[a-z][a-z0-9+.-]*:/i.test(src)) return src;
    return resolve(info.config_dir, src);
}
