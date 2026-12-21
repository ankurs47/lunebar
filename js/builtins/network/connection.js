// "Connection", a part of the network dropdown (network_details.js): the link's addresses and the
// live rates; the rates feed runs while it shows.
import { format, w } from '../../lunebar/api.js';
import { service_of } from '../source.js';
import { carrier } from './shared.js';

/**
 * @typedef {import('../../lunebar/services/svc.js').NetworkLink} NetworkLink
 * @typedef {import('../../lunebar/services/svc.js').NetworkService} NetworkService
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
            w.facts(
                [
                    ['IP', text((l) => l.addresses.get())],
                    ['Gateway', text((l) => l.gateway.get())],
                    ['DNS', text((l) => l.dns.get())],
                    ['MAC', text((l) => l.hw_address.get())],
                ],
                {
                    key: (/** @type {unknown[]} */ [caption]) => caption,
                    gap: 'md',
                    // A list a value per line (GTK cuts a multi-line label to its first line
                    // when it ellipsizes), and one long value wraps.
                    wrap: true,
                },
            ),
            rates(n, link),
        ],
        { class: 'connection', tone: 'info', visible: () => link() !== null },
    );
}

/** A rate's width in characters, the widest (`↓ 999.9 KB/s`), so it doesn't jitter. */
const RATE_CHARS = 12;

/**
 * A fact's text from the link: a list a value per line, a missing value (or link) empty.
 *
 * @param {NetworkLink | null} l
 * @param {(l: NetworkLink) => unknown} read
 */
function link_text(l, read) {
    const v = l ? read(l) : null;
    if (Array.isArray(v)) return v.join('\n');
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
            w.label(shown('↓', n.rx_rate), { xalign: 0, tone: 'info', min_chars: RATE_CHARS }),
            w.label(shown('↑', n.tx_rate), { xalign: 0, tone: 'success', min_chars: RATE_CHARS }),
        ],
        { class: 'rates', gap: 'lg' },
    );
}
