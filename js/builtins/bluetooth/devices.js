// Parts of the Bluetooth dropdown (bluetooth_details.js), each also a `bar.dropdowns` part:
// "Devices", the paired and connected ones, a click connecting or disconnecting, with a forget
// button; and "Nearby", a "Search for devices" button that scans while the list it opens shows (the
// service's `discovery` hold), a click pairing a device then connecting it, one at a time. Both are
// hidden while Bluetooth is off. Pairing a device that asks for a code needs an agent (such as
// blueman's).
import { action, format, icon, state, w } from '../../lunebar/api.js';
import { service_of } from '../source.js';
import { device_icon } from './shared.js';

/**
 * @typedef {import('../../lunebar/services/svc.js').BluetoothService} BluetoothService
 * @typedef {import('../../lunebar/services/svc.js').BluetoothDevice} BluetoothDevice
 * @typedef {{ source?: BluetoothService }} PartOptions `source`: a service in place of
 *   `svc.bluetooth`
 */

/**
 * "Devices": the paired and connected devices, connected first; hidden without any.
 * `bar.dropdowns.bluetooth_devices`.
 *
 * @param {PartOptions} [options]
 */
export function bluetooth_devices({ source } = {}) {
    const b = /** @type {BluetoothService} */ (service_of(source, 'bluetooth'));
    const known = () => (b.powered.get() ? devices(b).filter(is_known) : []);
    return w.section('Devices', [w.each(known, known_row)], {
        class: 'bluetooth_devices',
        tone: 'info',
        visible: () => known().length > 0,
    });
}

/**
 * "Nearby": a button that searches for devices to pair, and while searching, the devices found.
 * `bar.dropdowns.bluetooth_nearby`.
 *
 * @param {PartOptions} [options]
 */
export function bluetooth_nearby({ source } = {}) {
    const b = /** @type {BluetoothService} */ (service_of(source, 'bluetooth'));
    const searching = state(false);
    // The section's, not a row's: a device leaves the list once paired, while it connects.
    const pairing = pairer();
    return w.section(
        'Nearby',
        [
            w.show(
                () => !searching.get(),
                () =>
                    w.button([w.icon(icon.refresh), 'Search for devices'], {
                        class: 'search',
                        halign: 'start',
                        emphasis: 'dim',
                        on_click: () => searching.set(true),
                    }),
            ),
            // Built while searching and on, so the scan runs only then.
            w.show(
                () => searching.get() && b.powered.get(),
                () => found(b, pairing),
            ),
        ],
        { class: 'bluetooth_nearby', tone: 'info', visible: b.powered },
    );
}

/**
 * The devices a scan finds, scanning while built; "Searching…" until one is.
 *
 * @param {BluetoothService} b
 * @param {Pairing} pairing
 */
function found(b, pairing) {
    // A `source` may have no intents to hold.
    if (typeof b.hold === 'function') b.hold('discovery');
    const nearby = () => devices(b).filter((d) => !is_known(d));
    return w.column(
        [
            w.label('Searching…', {
                class: 'scan_state',
                emphasis: 'muted',
                xalign: 0,
                visible: () => nearby().length === 0,
            }),
            w.each(nearby, (/** @type {BluetoothDevice} */ d) => nearby_row(d, pairing)),
        ],
        { class: 'nearby' },
    );
}

/** @param {BluetoothService} b */
function devices(b) {
    return /** @type {BluetoothDevice[]} */ (b.devices.get());
}

/** @param {BluetoothDevice} d */
const is_known = (d) => d.paired.get() || d.connected.get();

/**
 * A known device: a click connects or disconnects it; its battery, and a forget button.
 *
 * @param {BluetoothDevice} d
 */
function known_row(d) {
    // Where a click is taking it: `connected` may flip before the call returns.
    const going = state(/** @type {'connect' | 'disconnect' | null} */ (null));
    const toggle = action(function* () {
        going.set(d.connected.peek() ? 'disconnect' : 'connect');
        try {
            yield going.peek() === 'connect' ? d.connect_device() : d.disconnect_device();
        } finally {
            going.set(null);
        }
    });
    const forget = action(() => d.forget());
    const busy = () => d.busy.get() || toggle.running.get();
    const status = () => {
        const to = going.get();
        if (to !== null) return to === 'connect' ? 'Connecting…' : 'Disconnecting…';
        // Busy from elsewhere, such as the connect after a pairing.
        if (busy()) return 'Connecting…';
        return d.connected.get() ? 'Connected' : null;
    };
    const level = () => d.battery.get();
    return w.row([
        w.item({
            icon: () => device_icon(d),
            title: () => d.name.get(),
            subtitle: status,
            trailing: w.label(() => format.percent(level()), {
                class: 'battery',
                emphasis: 'dim',
                visible: () => level() !== null,
            }),
            busy,
            error: () => toggle.error.get() ?? forget.error.get(),
            class: { device: true, connected: d.connected },
            selected: d.connected,
            hexpand: true,
            tooltip: () => `${d.connected.get() ? 'Disconnect' : 'Connect'} ${d.name.get()}`,
            sensitive: () => !busy(),
            on_click: () => toggle(),
        }),
        w.icon_button(icon.close, {
            class: 'forget',
            tone: 'danger',
            emphasis: 'muted',
            tooltip: () => `Forget ${d.name.get()}`,
            confirm: 'Click again to forget',
            sensitive: () => !busy() && !forget.running.get(),
            on_click: () => forget(),
        }),
    ]);
}

/**
 * @typedef {{ run: import('../../lunebar/helpers/action.js').Action<[BluetoothDevice], void>,
 *   id: import('../../lunebar/reactive/signal.js').State<string | null> }} Pairing pairing one device at a time, and
 *   which: the one under way, or the last tried
 */

/**
 * Pairs a device, then connects it.
 *
 * @returns {Pairing}
 */
function pairer() {
    const id = state(/** @type {string | null} */ (null));
    const run = action(function* (/** @type {BluetoothDevice} */ d) {
        id.set(d.id);
        yield d.pair();
        yield d.connect_device();
    });
    return { run, id };
}

/**
 * A device found nearby: a click pairs it, then connects it.
 *
 * @param {BluetoothDevice} d
 * @param {Pairing} pairing
 */
function nearby_row(d, pairing) {
    const mine = () => pairing.id.get() === d.id;
    const busy = () => d.busy.get() || (mine() && pairing.run.running.get());
    return w.item({
        icon: () => device_icon(d),
        title: () => d.name.get(),
        subtitle: () => (busy() ? 'Pairing…' : null),
        busy,
        error: () => (mine() ? pairing.run.error.get() : null),
        class: { device: true },
        emphasis: 'dim',
        tooltip: () => `Pair with ${d.name.get()}`,
        sensitive: () => !busy() && !pairing.run.running.get(),
        on_click: () => pairing.run(d),
    });
}
