// The `status:` common prop (widgets.md): the state of the async work a widget shows, as one of
// the classes `.pending`, `.failed` and `.stale` and a line in its tooltip. A dropdown's line above
// its content is status_line.js. Imports no primitive: common_props.js takes its check.

import { ago } from '../../helpers/format.js';
import { State } from '../../reactive/signal.js';
import { has_status, STATUS } from '../../reactive/status_protocol.js';
import { every } from '../../reactive/time.js';
import { bind } from './bind.js';
import { tooltip_reader } from './tooltip.js';

/** @typedef {import('../../reactive/status_protocol.js').Phase} Phase */
/** @typedef {import('../../reactive/status_protocol.js').StatusProtocol} Status */

const PHASES = /** @type {const} */ (['pending', 'failed', 'stale']);

/**
 * The `status` prop's check: a source (a poll, an async derive, `bar.follow`) or an action, which
 * is whatever answers the status protocol.
 *
 * @type {import('../../validate/checks.js').Check<Status>}
 */
export const check_status = (v) => {
    if (has_status(v)) return null;
    return 'a poll, an async derive, a source, bar.follow or an action';
};

/**
 * Applies `bp`'s `status` to `widget`: its class, and its line after the `tooltip` prop's text.
 *
 * @param {import('./widget.js').Widget} widget
 * @param {import('./blueprint.js').Blueprint} bp
 * @param {import('./mount.js').Mount} mount
 * @param {(property: string, v: string | null) => void} set_tooltip
 */
export function apply_status(widget, bp, mount, set_tooltip) {
    const status = /** @type {Status} checked by the prop */ (bp.props.status);
    const report = status[STATUS]();
    const { phase } = report;
    const what = `w.${bp.primitive.type} 'status'`;
    // Ticks each minute while the tooltip has a failure line, so its "5 min ago" moves on.
    const minutes = new State(0);
    const apply_phase = (/** @type {Phase | null} */ p) => {
        widget.remove_class(...PHASES);
        if (p) widget.add_class(p);
        if (p === 'failed' || p === 'stale') every(60, () => minutes.set(minutes.peek() + 1));
    };
    bind(mount.owner, phase, apply_phase, what);
    const markup = 'tooltip_markup' in bp.props;
    const key = markup ? 'tooltip_markup' : 'tooltip';
    const own = tooltip_reader(bp, key);
    const tooltip = () => {
        minutes.get();
        const failure = failure_line(report, phase.get());
        const lines = [own(), markup && failure ? escape_markup(failure) : failure];
        return lines.filter((l) => l).join('\n') || null;
    };
    const property = markup ? 'tooltip_markup' : 'tooltip_text';
    bind(mount.owner, tooltip, (v) => set_tooltip(property, v), what);
}

/**
 * The tooltip's line while failed or stale: `Update failed 5 min ago: <reason>`, or for work with
 * no failure time (an action) `Failed: <reason>`.
 *
 * @param {import('../../reactive/status_protocol.js').StatusReport} report
 * @param {Phase | null} phase
 * @returns {string | null}
 */
function failure_line(report, phase) {
    if (phase !== 'failed' && phase !== 'stale') return null;
    const reason = reason_of(report.error());
    const at = report.failed_at();
    return at === null ? `Failed: ${reason}` : `Update failed ${ago(at, Date.now())}: ${reason}`;
}

/**
 * An error's `reason`, else its message.
 *
 * @param {unknown} e
 * @returns {string}
 */
export function reason_of(e) {
    if (e instanceof Error) {
        const { reason } = /** @type {{ reason?: unknown }} */ (e);
        return typeof reason === 'string' && reason !== '' ? reason : e.message;
    }
    return String(e);
}

/**
 * `s` as Pango markup showing it as it is, for the line after a `tooltip_markup`.
 *
 * @param {string} s
 */
function escape_markup(s) {
    return s.replace(/[&<>"']/g, (c) => `&#${c.charCodeAt(0)};`);
}
