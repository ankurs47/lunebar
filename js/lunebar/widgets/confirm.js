// The `confirm` option of `w.button` and `w.icon_button` (widgets.md): `on_click` runs on a second
// click within the timeout, through `bar.arming` (arming.js). The first click arms the control:
// the `armed` class, the prompt as its tooltip and a line draining over the timeout.
import { arming } from '../arming.js';
import { duration, text } from '../checks.js';
import { is_plain_object } from '../config.js';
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

/** @type {import('./props.js').Check<Confirm>} */
export const check_confirm = (v) => {
    if (v === true || typeof v === 'string') return null;
    const fits = (/** @type {Record<string, unknown>} */ o) =>
        Object.keys(o).every((k) => k === 'prompt' || k === 'timeout') &&
        (o.prompt === undefined || text(o.prompt) === null) &&
        (o.timeout === undefined || duration(o.timeout) === null);
    return is_plain_object(v) && fits(v) ? null : 'true, a prompt, or { prompt, timeout }';
};

/**
 * The props' `check` part for `confirm`: it guards `on_click`, so it needs one.
 *
 * @param {Record<string, unknown>} props
 */
export function confirm_needs_click(props) {
    return 'confirm' in props && !('on_click' in props) ? "'confirm' needs on_click" : null;
}

/**
 * Arms `widget` for `bp`'s `confirm`, under the mount's owner: `content` over the draining line,
 * as the widget's child, and what `on_click` runs through.
 *
 * @param {Widget} widget the control
 * @param {Widget | null} content its child
 * @param {import('./blueprint.js').Blueprint} bp
 * @param {import('./mount.js').Mount} mount
 * @returns {(run: () => unknown) => () => unknown}
 */
export function confirmation(widget, content, bp, mount) {
    const { prompt, timeout } = options_of(/** @type {Confirm} checked */ (bp.props.confirm));
    const armed = mount.owner.run(() => arming({ timeout }));
    widget.set('child', over_line(content, armed, mount));
    show_armed(widget, armed, prompt, mount);
    return (run) => () => armed.press(KEY, run);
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
 * @param {import('../arming.js').Arming} armed
 * @param {import('./mount.js').Mount} mount
 */
function over_line(content, armed, mount) {
    const overlay = mount.owner.run(() => new Widget('overlay'));
    if (content) overlay.set('child', content);
    const edge = mount.owner.run(() => new Widget('box', { orientation: 'vertical' }));
    edge.set('valign', 'end');
    fill_box(edge, [armed.line(KEY)], mount);
    overlay.place(edge, null);
    return overlay;
}

/**
 * The `armed` class and the prompt as the tooltip while armed; the tooltip it had comes back.
 *
 * @param {Widget} widget
 * @param {import('../arming.js').Arming} armed
 * @param {string} prompt
 * @param {import('./mount.js').Mount} mount
 */
function show_armed(widget, armed, prompt, mount) {
    /** @type {unknown} */
    let before = null;
    const apply = (/** @type {string | null} */ key) => {
        if (key !== null) {
            before = widget.get('tooltip_text');
            widget.add_class('armed');
            widget.set('tooltip_text', prompt);
        } else if (widget.has_class('armed')) {
            widget.remove_class('armed');
            widget.set('tooltip_text', before ?? null);
        }
    };
    bind(mount.owner, armed.armed, apply, "the 'confirm' state");
}
