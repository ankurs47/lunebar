// "Connection", a part of the network dropdown (network_details.js): the link's addresses and the
// live rates; the rates feed runs while it shows.
import { format, w } from '../index.js';
import { carrier } from './network.js';
import { service_of } from './source.js';

/**
 * @typedef {import('../svc.js').NetworkLink} NetworkLink
 * @typedef {import('../svc.js').NetworkService} NetworkService
 * @typedef {{ source?: NetworkService }} PartOptions `source`: a service in place of `svc.network`
 */

/**
 * "Connection": the link's addresses, gateway, DNS and MAC, and the rates now; hidden while
 * offline. `bar.dropdowns.network_connection`.
 *
 * @param {PartOptions} [options]
 */
export function network_connection({ source } = {}) {
    const n = /** @type {NetworkService} */ (service_of(source, 'network'));
    const link = () => carrier(n);
    /** @param {(l: NetworkLink) => unknown} read */
    const text = (read) => () => link_text(link(), read);
    return w.section(
        'Connection',
        [
            w.fact(
                'IP',
                text((l) => l.addresses.get()),
            ),
            w.fact(
                'Gateway',
                text((l) => l.gateway.get()),
            ),
            w.fact(
                'DNS',
                text((l) => l.dns.get()),
            ),
            w.fact(
                'MAC',
                text((l) => l.hw_address.get()),
            ),
            rates(n, link),
        ],
        { class: 'network_section connection', visible: () => link() !== null },
    );
}

/**
 * A fact's text from the link: a list joined, a missing value (or link) empty.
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
    const shown = (arrow, rate) => () => {
        if (!link()) return '';
        const r = rate.get();
        return r == null ? '' : `${arrow} ${format.rate(r)}`;
    };
    return w.row(
        [
            w.label(shown('↓', n.rx_rate), { class: 'rx', xalign: 0 }),
            w.label(shown('↑', n.tx_rate), { class: 'tx', xalign: 0 }),
        ],
        { class: 'rates' },
    );
}
