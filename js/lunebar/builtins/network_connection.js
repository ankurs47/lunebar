// "Connection", a part of the network dropdown (network_details.js): the link's addresses and the
// live rates; the rates feed runs while it shows.

import { row } from '../widgets/box.js';
import { label } from '../widgets/label.js';
import { service_of } from './builtin.js';
import { carrier } from './network.js';
import { caption, section } from './network_parts.js';

/**
 * @typedef {import('../svc.js').NetworkLink} NetworkLink
 * @typedef {import('../svc.js').NetworkService} NetworkService
 * @typedef {import('./network_parts.js').PartOptions} PartOptions
 */

/**
 * "Connection": the link's addresses, gateway, DNS and MAC, and the rates now; hidden while
 * offline. `bar.dropdowns.network_connection`.
 *
 * @param {PartOptions} [options]
 */
export function network_connection({ source } = {}) {
    const n = service_of(source, 'network');
    const link = () => carrier(n);
    /** @param {(l: NetworkLink) => unknown} read */
    const text = (read) => () => link_text(link(), read);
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
        rates(n, link),
    ]);
}

/**
 * A field's text from the link: a list joined, a missing value (or link) empty.
 *
 * @param {NetworkLink | null} l
 * @param {(l: NetworkLink) => unknown} read
 */
function link_text(l, read) {
    const v = l ? read(l) : null;
    if (Array.isArray(v)) return v.join(', ');
    return typeof v === 'string' ? v : '';
}

/**
 * A field's caption and value; hidden while the value is empty.
 *
 * @param {string} name
 * @param {() => string} value
 */
function field(name, value) {
    return row([caption(name), label(value, { class: 'value', xalign: 0, wrap: true })], {
        class: 'field',
        visible: () => value() !== '',
    });
}

/**
 * The rates now, down and up.
 *
 * @param {NetworkService} n
 * @param {() => NetworkLink | null} link
 */
function rates(n, link) {
    // Read only while connected, so a dropdown opened offline doesn't run the rates feed.
    /**
     * @param {string} arrow
     * @param {NetworkService['rx_rate']} rate
     */
    const shown = (arrow, rate) => () => (link() ? `${arrow} ${format_rate(rate.get())}` : '');
    return row(
        [
            label(shown('↓', n.rx_rate), { class: 'rx', xalign: 0 }),
            label(shown('↑', n.tx_rate), { class: 'tx', xalign: 0 }),
        ],
        { class: 'rates' },
    );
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
