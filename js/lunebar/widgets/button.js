// `w.button`: a clickable area, as a GtkButton (widgets.md). Its content is a child, or several
// side by side: `w.button('Go', { on_click })`, `w.button([w.icon(name), 'Go'], { on_click })`.
import { define } from './blueprint.js';
import { apply_common } from './common.js';
import { COMMON_PROPS } from './common_props.js';
import { box_host, build, fill } from './mount.js';
import { Range } from './range.js';
import { Widget } from './widget.js';

/** `w.button(content, { on_click })`. */
export const button = define({
    type: 'button',
    content: ['children'],
    props: { ...COMMON_PROPS },
    build(bp, mount) {
        const widget = new Widget('button');
        if (bp.children.length === 1) widget.set('child', build(bp.children[0], mount));
        else if (bp.children.length > 1) widget.set('child', row_of(bp.children, mount));
        apply_common(widget, bp, mount);
        return widget;
    },
});

/**
 * @param {readonly unknown[]} children
 * @param {import('./mount.js').Mount} mount
 */
function row_of(children, mount) {
    const row = new Widget('box');
    fill(new Range(box_host(row)), children, mount);
    return row;
}
