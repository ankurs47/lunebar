// The Bluetooth dropdown (builtins.md, `w.bluetooth`; `bar.dropdowns.bluetooth`): a panel whose
// header has the adapter's state and the power switch, then the known devices and the search for
// nearby ones (bluetooth_devices.js), then the manager button in the footer. Built per open.
import { icon, w } from '../../lunebar/api.js';
import { service_of } from '../source.js';
import { bluetooth_devices, bluetooth_nearby } from './devices.js';
import { connected, state_icon } from './shared.js';

/**
 * @typedef {import('../../lunebar/services/svc.js').BluetoothService} BluetoothService
 *
 * @typedef {object} DetailsOptions
 * @property {BluetoothService} [source] a service in place of `svc.bluetooth`
 * @property {string[] | null} [manager] the manager button's command; `null` drops the button
 */

const MANAGER = ['blueman-manager'];

/**
 * The dropdown's content.
 *
 * @param {DetailsOptions} [options]
 */
export function bluetooth_details({ source, manager = MANAGER } = {}) {
    const b = /** @type {BluetoothService} */ (service_of(source, 'bluetooth'));
    return w.panel({
        class: 'bluetooth_details',
        tone: 'info',
        title: () => title(b),
        icon: () => state_icon(b),
        actions: [
            w.switch(b.powered, {
                valign: 'center',
                tooltip: () => (b.powered.get() ? 'Turn Bluetooth off' : 'Turn Bluetooth on'),
            }),
        ],
        body: [bluetooth_devices({ source }), bluetooth_nearby({ source })],
        empty: {
            icon: icon.bluetooth_off,
            title: 'Bluetooth is off',
            note: 'Turn it on to see your devices',
        },
        ...(manager ? { footer: manager_button(manager) } : {}),
    });
}

/**
 * "Bluetooth off", "Bluetooth", or "2 connected".
 *
 * @param {BluetoothService} b
 */
function title(b) {
    if (!b.powered.get()) return 'Bluetooth off';
    const n = connected(b).length;
    return n === 0 ? 'Bluetooth' : `${n} connected`;
}

/**
 * The button that opens the Bluetooth manager; a command click closes the dropdown.
 *
 * @param {string[]} manager
 */
function manager_button(manager) {
    return w.button([w.icon(icon.settings), 'Bluetooth settings'], {
        class: 'manager',
        halign: 'end',
        emphasis: 'dim',
        on_click: manager,
    });
}
