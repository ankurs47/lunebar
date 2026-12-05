// `w.switch`: an on/off toggle, as a GtkSwitch (widgets.md, "Inputs are controlled"). It shows its
// `active` signal; flipping it calls `on_toggle` with the state asked for, and GTK draws it as
// pending until the signal confirms.
import { call } from '../task.js';
import { bind_prop } from './bind.js';
import { define } from './blueprint.js';
import { apply_common } from './common.js';
import { COMMON_PROPS } from './common_props.js';
import { boolean, callback, fixed, value } from './props.js';
import { Widget } from './widget.js';

/** `w.switch(active, { on_toggle })`. */
export const toggle_switch = define({
    type: 'switch',
    content: ['active'],
    props: { ...COMMON_PROPS, active: value(boolean), on_toggle: fixed(callback) },
    build(bp, mount) {
        const widget = new Widget('switch');
        // `state` first: the switch then asks for the state it has, which isn't a toggle.
        bind_prop(bp, 'active', mount, (v) => {
            widget.set('state', v);
            widget.set('active', v);
        });
        const on_toggle = bp.props.on_toggle;
        if (typeof on_toggle === 'function') {
            widget.on('toggle', (active) =>
                call(mount.owner, 'w.switch on_toggle', on_toggle, active),
            );
        }
        apply_common(widget, bp, mount);
        return widget;
    },
});
