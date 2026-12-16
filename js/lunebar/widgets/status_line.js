// The line `w.panel` puts under its header for its `status`, and `w.list` above its rows:
// "Loading…" while pending, "Update failed: <reason>" while failed or stale, hidden otherwise.

import { label } from './label.js';
import { error_of, phase_of, reason_of } from './status.js';

/**
 * The label saying how `status` stands, wrapping.
 *
 * @param {import('./status.js').Status} status
 */
export function status_line(status) {
    const phase = phase_of(status);
    const text = () => {
        const p = phase.get();
        if (p === 'pending') return 'Loading…';
        return p ? `Update failed: ${reason_of(error_of(status))}` : '';
    };
    return label(text, {
        class: () => `status_line ${phase.get() ?? ''}`,
        visible: () => phase.get() !== null,
        wrap: true,
        xalign: 0,
    });
}
