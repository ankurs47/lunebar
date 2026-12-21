// `w.switch`: an on/off toggle, as a GtkSwitch (widgets.md, "Inputs are controlled"). It shows its
// `active` signal; flipping it sets a writable `active`, or calls `on_toggle`, with the state asked
// for, and GTK draws it as pending until the signal confirms.

import { boolean, callback } from '../../validate/checks.js';
import { bind_prop } from '../runtime/bind.js';
import { define } from '../runtime/blueprint.js';
import { apply_common, input_of, needs_input } from '../runtime/common.js';
import { COMMON_PROPS } from '../runtime/common_props.js';
import { fixed, value } from '../runtime/props.js';

/** `w.switch(active, { on_toggle })`. */
export const toggle_switch = define({
    type: 'switch',
    content: ['active'],
    props: { ...COMMON_PROPS, active: value(boolean), on_toggle: fixed(callback) },
    check: needs_input('active', 'on_toggle'),
    build(bp, mount) {
        const widget = mount.widget('switch');
        /** The signal's last value, as shown. */
        let shown = false;
        // `state` first: the switch then asks for the state it has, which isn't a toggle.
        const show = (/** @type {boolean} */ v) => {
            shown = v;
            widget.set('state', v);
            widget.set('active', v);
        };
        bind_prop(bp, 'active', mount, show);
        const set = input_of(bp, 'active', 'on_toggle', mount);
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
        mount.on(widget, 'toggle', (active) => {
            const result = set(active);
            if (result instanceof Promise) result.then(show_signal, show_signal);
        });
        return apply_common(widget, bp, mount);
    },
});
