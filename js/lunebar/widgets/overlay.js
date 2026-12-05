// `w.overlay`: children stacked on a base child, as a GtkOverlay (widgets.md): a badge on an icon.
// The first child is the base, which sizes the overlay; the rest are placed over it with
// `halign`/`valign`.
import { define } from './blueprint.js';
import { apply_common } from './common.js';
import { COMMON_PROPS } from './common_props.js';
import { box_host, build, fill } from './mount.js';
import { Range } from './range.js';
import { Widget } from './widget.js';

/** `w.overlay([base, ...overlays])`. */
export const overlay = define({
    type: 'overlay',
    content: ['children'],
    props: { ...COMMON_PROPS },
    build(bp, mount) {
        const widget = new Widget('overlay');
        const [base, ...overlays] = bp.children;
        if (base !== undefined) widget.set('child', build(base, mount));
        fill(new Range(box_host(widget)), overlays, mount);
        apply_common(widget, bp, mount);
        return widget;
    },
});
