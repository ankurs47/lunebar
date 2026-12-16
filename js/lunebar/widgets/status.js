// The `status:` common prop (widgets.md): the state of the async work a widget shows, as one of
// the classes `.pending`, `.failed` and `.stale` and a line in its tooltip. A dropdown's line above
// its content is status_line.js. Imports no primitive: common_props.js takes its check.

import { AsyncDerive } from '../async_derive.js';
import { ago } from '../format.js';
import { Derive, PENDING, Signal, State } from '../signal.js';
import { Source } from '../source.js';
import { every } from '../time.js';
import { bind } from './bind.js';
import { report_at } from './site.js';
import { as_tooltip } from './tooltip.js';

/** @typedef {'pending' | 'failed' | 'stale'} Phase */

/** @typedef {{ (...args: any[]): unknown, running: State<boolean>, error: State<any> }} Action */

/** @typedef {Source | Action} Status */

const PHASES = /** @type {const} */ (['pending', 'failed', 'stale']);

/**
 * The `status` prop's check: a source (a poll, an async derive, `bar.follow`) or an action.
 *
 * @type {import('../checks.js').Check<Status>}
 */
export const check_status = (v) => {
    if (v instanceof Source || is_action(v)) return null;
    return 'a poll, an async derive, a source, bar.follow or an action';
};

/**
 * @param {unknown} v
 * @returns {v is Action}
 */
function is_action(v) {
    if (typeof v !== 'function') return false;
    const { running, error } = /** @type {Partial<Action>} */ (v);
    return running instanceof State && error instanceof State;
}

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
    const phase = phase_of(status);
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
    const tooltip = () => {
        minutes.get();
        const failure = failure_line(status, phase.get());
        const lines = [own_tooltip(bp, key), markup && failure ? escape_markup(failure) : failure];
        return lines.filter((l) => l).join('\n') || null;
    };
    const property = markup ? 'tooltip_markup' : 'tooltip_text';
    bind(mount.owner, tooltip, (v) => set_tooltip(property, v), what);
}

/**
 * The status's phase, or null when it has a value and the last run didn't fail. An action is
 * pending while running, and failed after a failure: it has no value to be stale.
 *
 * @param {Status} status
 * @returns {Signal<Phase | null>}
 */
export function phase_of(status) {
    if (status instanceof Source) {
        return new Derive(() => {
            const failed = error_of(status) !== null;
            // Tracked, so a plain source counts the widget as a reader.
            if (status.pending.get()) return failed ? 'failed' : 'pending';
            return failed ? 'stale' : null;
        });
    }
    return new Derive(() => {
        if (status.running.get()) return 'pending';
        return status.error.get() === null ? null : 'failed';
    });
}

/**
 * The status's last failure, tracked; a plain source has none.
 *
 * @param {Status} status
 */
export function error_of(status) {
    if (status instanceof AsyncDerive) return status.error.get();
    return status instanceof Source ? null : status.error.get();
}

/**
 * The tooltip prop's text, null while pending; a value that isn't text is reported.
 *
 * @param {import('./blueprint.js').Blueprint} bp
 * @param {'tooltip' | 'tooltip_markup'} key
 * @returns {string | null}
 */
function own_tooltip(bp, key) {
    const given = as_tooltip(bp.props[key]);
    let v;
    try {
        v = given instanceof Signal ? given.get() : typeof given === 'function' ? given() : given;
    } catch (e) {
        if (e === PENDING) return null;
        throw e;
    }
    const expected = bp.primitive.props[key].check(v);
    if (expected)
        report_at(bp.site, `w.${bp.primitive.type}: '${key}': expected ${expected}`, 'a prop');
    return v == null || expected ? null : String(v);
}

/**
 * The tooltip's line while failed or stale: `Update failed 5 min ago: <reason>`, or for an action
 * `Failed: <reason>`.
 *
 * @param {Status} status
 * @param {Phase | null} phase
 * @returns {string | null}
 */
function failure_line(status, phase) {
    if (phase !== 'failed' && phase !== 'stale') return null;
    const reason = reason_of(error_of(status));
    if (!(status instanceof AsyncDerive)) return `Failed: ${reason}`;
    return `Update failed ${ago(status.failed_at, Date.now())}: ${reason}`;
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
