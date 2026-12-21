// `w.bluetooth` (builtins.md): the adapter on the bar as an icon (off, on, or connected), with how
// many devices are connected when more than one. A click opens the devices
// (bluetooth_details.js); a middle click turns Bluetooth on or off. Hidden without an adapter, and
// with `when_off: 'hide'` while it's off.

import { check, w } from '../../lunebar/api.js';
import { command_or_null, service_of, service_with } from '../source.js';
import { bluetooth_details } from './details.js';
import { connected, state_icon, summary } from './shared.js';

/**
 * @typedef {import('../../lunebar/services/svc.js').BluetoothService} BluetoothService
 * @typedef {import('../../lunebar/services/svc.js').BluetoothDevice} BluetoothDevice
 */

/** `w.bluetooth({ when_off, count, manager, source })`. */
export const bluetooth = w.define('bluetooth', {
    options: {
        when_off: check.one_of('show', 'hide'),
        count: check.boolean,
        manager: command_or_null,
        source: service_with('devices'),
    },
    fixed: ['when_off', 'count', 'manager', 'source'],
    render(_, { when_off = 'show', count = true, manager, source }) {
        const b = /** @type {BluetoothService} */ (service_of(source, 'bluetooth'));
        const n = () => connected(b).length;
        const parts = [w.icon(() => state_icon(b))];
        if (count)
            parts.push(w.label(() => String(n()), { class: 'count', visible: () => n() > 1 }));
        return w.row(parts, {
            class: { off: () => !b.powered.get(), connected: () => n() > 0 },
            emphasis: () => (b.powered.get() ? null : 'muted'),
            visible: () => b.available.get() && (when_off === 'show' || b.powered.get()),
            tooltip: {
                title: () => summary(b),
                hints: { click: 'see the devices', middle_click: 'turn Bluetooth on or off' },
            },
            on_middle_click: () => b.powered.set(!b.powered.peek()),
            dropdown: w.dropdown(() => bluetooth_details({ source, manager })),
        });
    },
});
