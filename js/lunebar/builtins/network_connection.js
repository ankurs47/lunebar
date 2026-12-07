// "Connection", a part of the network dropdown (network_details.js): the link's addresses and the
// live rates; the rates feed runs while it shows.
import { svc } from '../svc.js';
import { row } from '../widgets/box.js';
import { label } from '../widgets/label.js';
import { carrier } from './network.js';
import { caption, section } from './network_parts.js';

/**
 * @typedef {import('../svc.js').NetworkLink} NetworkLink
 * @typedef {import('./network_parts.js').PartOptions} PartOptions
 */

/**
 * "Connection": the link's addresses, gateway, DNS and MAC, and the rates now; hidden while
 * offline. `bar.dropdowns.network_connection`.
 *
 * @param {PartOptions} [options]
 */
export function network_connection({ source } = {}) {
    const n = source ?? svc.network;
    const link = () => carrier(n);
    /**
     * A field's text from the link: a list joined, a missing value empty.
     *
     * @param {(l: NetworkLink) => unknown} read
     * @returns {() => string}
     */
    const text = (read) => () => {
        const l = link();
        const v = l ? read(l) : null;
        if (Array.isArray(v)) return v.join(', ');
        return typeof v === 'string' ? v : '';
    };
    /**
     * @param {string} name
     * @param {() => string} value
     */
    const field = (name, value) =>
        row([caption(name), label(value, { class: 'value', xalign: 0, wrap: true })], {
            class: 'field',
            visible: () => value() !== '',
        });
    const rates = row(
        [
            // Read only while connected, so a dropdown opened offline doesn't run the rates feed.
            label(() => (link() ? `↓ ${format_rate(n.rx_rate.get())}` : ''), {
                class: 'rx',
                xalign: 0,
            }),
            label(() => (link() ? `↑ ${format_rate(n.tx_rate.get())}` : ''), {
                class: 'tx',
                xalign: 0,
            }),
        ],
        { class: 'rates' },
    );
    return section('Connection', 'connection', () => link() !== null, [
        field(
            'IP',
            text((l) => l.addresses.get()),
        ),
        field(
            'Gateway',
            text((l) => l.gateway.get()),
        ),
        field(
            'DNS',
            text((l) => l.dns.get()),
        ),
        field(
            'MAC',
            text((l) => l.hw_address.get()),
        ),
        rates,
    ]);
}

/**
 * Bytes per second as "1.2 MB/s", "340 KB/s", "12 B/s"; "—" while unknown.
 *
 * @param {number} bytes
 */
export function format_rate(bytes) {
    if (!Number.isFinite(bytes)) return '—';
    const units = ['B/s', 'KB/s', 'MB/s', 'GB/s'];
    let value = bytes;
    let unit = 0;
    while (value >= 1000 && unit < units.length - 1) {
        value /= 1000;
        unit += 1;
    }
    const digits = unit === 0 || value >= 100 ? 0 : 1;
    return `${value.toFixed(digits)} ${units[unit]}`;
}
