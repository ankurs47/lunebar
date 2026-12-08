// `w.switch`: an on/off toggle, as a GtkSwitch (widgets.md, "Inputs are controlled"). It shows its
// `active` signal; flipping it calls `on_toggle` with the state asked for, and GTK draws it as
// pending until the signal confirms.

import { boolean, callback } from '../checks.js';
import { call } from '../task.js';
import { bind_prop } from './bind.js';
import { define } from './blueprint.js';
import { apply_common } from './common.js';
import { COMMON_PROPS } from './common_props.js';
import { fixed, value } from './props.js';
import { Widget } from './widget.js';

/** `w.switch(active, { on_toggle })`. */
export const toggle_switch = define({
    type: 'switch',
    content: ['active'],
    props: { ...COMMON_PROPS, active: value(boolean), on_toggle: fixed(callback) },
    build(bp, mount) {
        const widget = new Widget('switch');
        /** The signal's last value, as shown. */
        let shown = false;
        // `state` first: the switch then asks for the state it has, which isn't a toggle.
        const show = (/** @type {boolean} */ v) => {
            shown = v;
            widget.set('state', v);
            widget.set('active', v);
        };
        bind_prop(bp, 'active', mount, show);
        const on_toggle = bp.props.on_toggle;
        if (typeof on_toggle === 'function') {
            // An `on_toggle` that returns a Promise (a VPN connecting) is waited on, then the switch
            // shows its signal again: a flip that failed goes back.
            // Not after the switch is gone (a dropdown closed mid-toggle): its widget is freed.
            let alive = true;
            mount.owner.on_cleanup(() => {
                alive = false;
            });
            const show_signal = () => {
                if (alive) show(shown);
            };
            widget.on('toggle', (active) => {
                const result = call(mount.owner, 'w.switch on_toggle', on_toggle, active);
                if (result instanceof Promise) result.then(show_signal, show_signal);
            });
        }
        apply_common(widget, bp, mount);
        return widget;
    },
});
