// `w.icon_button`: an icon in a centred square hit target, as a GtkButton (widgets.md): 28 px at
// `md`, 32 at `lg` (base.css, `.icon_button`). A control like `w.button`: it needs a primary click
// action and takes `confirm`; give it a `tooltip`, which says what the icon does.
import { define } from '../runtime/blueprint.js';
import { value } from '../runtime/props.js';
import { CONTROL_PROPS, check_control, control } from './button.js';
import { icon_check, icon_image } from './icon.js';

/** `w.icon_button(bar.icon.close, { tooltip: 'Close', on_click })`. */
export const icon_button = define({
    type: 'icon_button',
    content: ['icon'],
    props: { ...CONTROL_PROPS, icon: value(icon_check) },
    required: ['icon'],
    check: check_control,
    build(bp, mount) {
        const widget = control(icon_image(bp, mount), bp, mount, ['icon_button']);
        if (!('valign' in bp.props)) widget.set('valign', 'center');
        if (!('halign' in bp.props)) widget.set('halign', 'center');
        return widget;
    },
});
