// The line `status:` puts above a dropdown's content (widgets.md): "Loading…" while pending,
// "Update failed: <reason>" while failed or stale, hidden otherwise.

import { Blueprint } from './blueprint.js';
import { label } from './label.js';
import { error_of, phase_of, reason_of } from './status.js';

/** The primitives that take the line. */
const CONTAINERS = ['column', 'row'];

/**
 * A dropdown's content with its status line as the first child, when it's a container given
 * `status`; anything else as it is.
 *
 * @param {import('./blueprint.js').Child} child
 * @returns {import('./blueprint.js').Child}
 */
export function with_status_line(child) {
    if (!(child instanceof Blueprint) || !('status' in child.props)) return child;
    if (!CONTAINERS.includes(child.primitive.type)) return child;
    const status = /** @type {import('./status.js').Status} checked by the prop */ (
        child.props.status
    );
    return new Blueprint(
        child.primitive,
        child.props,
        [status_line(status), ...child.children],
        child.site,
    );
}

/**
 * The label saying how `status` stands.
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
    });
}
