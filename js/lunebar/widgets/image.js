// `w.image`: a picture scaled to fit, as a GtkPicture (widgets.md). `src` is a path (relative to the
// config folder), a `file://` or `resource://` URI, or a Gdk.Paintable such as a texture a service
// made. `https://` sources wait for bar.http (#94).
import Gdk from 'gi://Gdk?version=4.0';
import Gio from 'gi://Gio';
import Gtk from 'gi://Gtk?version=4.0';
import Lunebar from 'gi://Lunebar';
import { bind_prop } from './bind.js';
import { define } from './blueprint.js';
import { apply_common, COMMON_PROPS } from './common.js';
import { one_of, value } from './props.js';

const FITS = {
    contain: Gtk.ContentFit.CONTAIN,
    cover: Gtk.ContentFit.COVER,
    fill: Gtk.ContentFit.FILL,
    scale_down: Gtk.ContentFit.SCALE_DOWN,
};

/** @type {import('./props.js').Check} */
const src_check = (v) => {
    if (v == null || v instanceof Gdk.Paintable) return null;
    if (typeof v !== 'string') return 'a path, a URI or a Gdk.Paintable';
    return /^https?:/.test(v)
        ? "a path or a file:// URI (http and https aren't supported yet)"
        : null;
};

/** `w.image('cover.png')` or `w.image({ src, fit })`. */
export const image = define({
    type: 'image',
    main: 'src',
    children: 'none',
    props: {
        ...COMMON_PROPS,
        src: value(src_check),
        fit: value(one_of(...Object.keys(FITS))),
    },
    build(bp, mount) {
        // Clipped to the CSS border-radius, since GTK CSS has no `overflow`.
        const widget = new Gtk.Picture({ overflow: Gtk.Overflow.HIDDEN });
        bind_prop(bp, 'src', mount, (v) => show_src(widget, v));
        bind_prop(bp, 'fit', mount, (v) =>
            widget.set_content_fit(FITS[/** @type {keyof FITS} */ (v)]),
        );
        apply_common(widget, bp, mount);
        return widget;
    },
});

/**
 * @param {Gtk.Picture} picture
 * @param {string | Gdk.Paintable | null} v
 */
function show_src(picture, v) {
    if (v == null || v === '') picture.set_paintable(null);
    else if (typeof v === 'string') picture.set_file(file_of(v));
    else picture.set_paintable(v);
}

/**
 * The file a `src` string names: a URI, or a path relative to the config folder.
 *
 * @param {string} src
 */
export function file_of(src) {
    if (/^[a-z][a-z0-9+.-]*:/i.test(src)) return Gio.File.new_for_uri(src);
    const config_dir = Gio.File.new_for_path(Lunebar.Runtime.get_default().config_dir);
    return config_dir.resolve_relative_path(src);
}
