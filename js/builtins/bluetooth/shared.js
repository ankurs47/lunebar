// What the Bluetooth widget and its dropdown share (builtins.md, `w.bluetooth`): the state read
// from the service, its icons and summary.
import { format, icon } from '../../lunebar/api.js';

/**
 * @typedef {import('../../lunebar/services/svc.js').BluetoothService} BluetoothService
 * @typedef {import('../../lunebar/services/svc.js').BluetoothDevice} BluetoothDevice
 */

/**
 * The connected devices.
 *
 * @param {BluetoothService} b
 * @returns {BluetoothDevice[]}
 */
export function connected(b) {
    return /** @type {BluetoothDevice[]} */ (b.devices.get()).filter((d) => d.connected.get());
}

/**
 * Off, on, or on with a device connected.
 *
 * @param {BluetoothService} b
 */
export function state_icon(b) {
    if (!b.powered.get()) return icon.bluetooth_off;
    return connected(b).length > 0 ? icon.bluetooth_connected : icon.bluetooth;
}

/**
 * "Bluetooth off", "No devices connected", "Pods · 80%", "2 devices connected: Pods, MX Master".
 *
 * @param {BluetoothService} b
 */
export function summary(b) {
    if (!b.powered.get()) return 'Bluetooth off';
    const on = connected(b);
    if (on.length === 0) return 'No devices connected';
    if (on.length === 1) {
        const [d] = on;
        const level = d.battery.get();
        return level === null ? d.name.get() : `${d.name.get()} · ${format.percent(level)}`;
    }
    return `${on.length} devices connected: ${on.map((d) => d.name.get()).join(', ')}`;
}

/** Icons for BlueZ's icon names, where one fits. */
const KIND_ICONS = /** @type {Record<string, keyof typeof icon>} */ ({
    'audio-headset': 'headset',
    'audio-headphones': 'headphones',
    'audio-card': 'speaker',
    'audio-speakers': 'speaker',
    'input-mouse': 'mouse',
    'input-keyboard': 'keyboard',
    'input-gaming': 'gamepad',
    phone: 'phone',
    'video-display': 'tv',
});

/**
 * A device's kind's icon, else Bluetooth's.
 *
 * @param {BluetoothDevice} d
 */
export function device_icon(d) {
    const name = KIND_ICONS[d.icon.get() ?? ''];
    return name ? icon[name] : icon.bluetooth;
}
