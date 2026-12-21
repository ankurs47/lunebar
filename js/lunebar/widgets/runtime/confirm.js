// The `confirm` option of `w.button` and `w.icon_button` (widgets.md): `on_click` runs on a second
// click within the timeout, through `bar.arming` (arming.js). The first click arms the control:
// the `armed` class, the prompt as its tooltip and a line draining over the timeout.

import { is_plain_object } from '../../core/util.js';
import { arming } from '../../helpers/arming.js';
import { duration, string } from '../../validate/checks.js';
import { bind } from './bind.js';
import { fill_box } from './mount.js';
import { Widget } from './widget.js';

/** The prompt when `confirm` doesn't give one. */
const PROMPT = 'Click again to confirm';
/** The one key a control arms. */
const KEY = 'confirm';

/**
 * @typedef {true | string | { prompt?: string, timeout?: number | string }} Confirm
 */

/**
 * What `apply_common` takes from `confirm`: what `on_click` runs through, and the prompt the
 * tooltip shows in place of its own while armed (`null` while not).
 *
 * @typedef {object} Confirmation
 * @property {(run: () => unknown) => () => unknown} guard
 * @property {import('../../reactive/signal.js').Signal<string | null>} prompt
 */

/** @type {import('./props.js').Check<Confirm>} */
export const check_confirm = (v) => {
    if (v === true || typeof v === 'string') return null;
    const fits = (/** @type {Record<string, unknown>} */ o) =>
        Object.keys(o).every((k) => k === 'prompt' || k === 'timeout') &&
        (o.prompt === undefined || string(o.prompt) === null) &&
        (o.timeout === undefined || duration(o.timeout) === null);
    return is_plain_object(v) && fits(v) ? null : 'true, a prompt, or { prompt, timeout }';
};

/**
 * Arms `widget` for `bp`'s `confirm`, under the mount's owner: `content` over the draining line
 * as the widget's child, and the `armed` class while armed.
 *
 * @param {Widget} widget the control
 * @param {Widget | null} content its child
 * @param {import('./blueprint.js').Blueprint} bp
 * @param {import('./mount.js').Mount} mount
 * @returns {Confirmation}
 */
export function confirmation(widget, content, bp, mount) {
    const { prompt, timeout } = options_of(/** @type {Confirm} checked */ (bp.props.confirm));
    const armed = mount.owner.run(() => arming({ timeout }));
    widget.set('child', over_line(content, armed, mount));
    const toggle = (/** @type {string | null} */ key) =>
        key === null ? widget.remove_class('armed') : widget.add_class('armed');
    bind(mount.owner, armed.armed, toggle, "the 'confirm' state");
    return {
        guard: (run) => () => armed.press(KEY, run),
        prompt: armed.armed.map((key) => (key === null ? null : prompt)),
    };
}

/**
 * @param {Confirm} confirm
 * @returns {{ prompt: string, timeout: number | string }}
 */
function options_of(confirm) {
    if (confirm === true) return { prompt: PROMPT, timeout: 3 };
    if (typeof confirm === 'string') return { prompt: confirm, timeout: 3 };
    return { prompt: confirm.prompt ?? PROMPT, timeout: confirm.timeout ?? 3 };
}

/**
 * `content` with the arming's line along its bottom edge.
 *
 * @param {Widget | null} content
 * @param {import('../../helpers/arming.js').Arming} armed
 * @param {import('./mount.js').Mount} mount
 */
function over_line(content, armed, mount) {
    const overlay = mount.widget('overlay');
    if (content) overlay.set('child', content);
    const edge = mount.widget('box', { orientation: 'vertical' });
    edge.set('valign', 'end');
    fill_box(edge, [armed.line(KEY)], mount);
    overlay.place(edge, null);
    return overlay;
}
