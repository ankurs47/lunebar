// `w.slider`: a draggable value, as a GtkScale (widgets.md, "Inputs are controlled"). It shows its
// `value` signal; moving it sets a writable value or calls `on_change`, with the value snapped to
// `step`, at most every 50 ms, or with `live: false` once on release; it follows the signal once
// the service confirms. While the pointer holds it, and after it lets go until the service
// answers, incoming values are ignored so it doesn't jump under the pointer or back.

import { current_owner } from '../../reactive/owner.js';
import { boolean, callback, number, optional_number, orientation } from '../../validate/checks.js';
import { bind_prop, bind_props } from '../runtime/bind.js';
import { define } from '../runtime/blueprint.js';
import { Bounds } from '../runtime/bounds.js';
import { apply_common, input_of, needs_input } from '../runtime/common.js';
import { COMMON_PROPS } from '../runtime/common_props.js';
import { fixed, value } from '../runtime/props.js';

const THROTTLE_MS = 50;
// Longer than a DDC/CI write's 5 s timeout.
const SETTLE_MS = 6000;

/**
 * `w.slider(value, { min, max, step, orientation, live, on_change })`; 0 to 100 in steps of 1 by
 * default.
 */
export const slider = define({
    type: 'slider',
    content: ['value'],
    props: {
        ...COMMON_PROPS,
        value: value(optional_number),
        min: value(number),
        max: value(number),
        step: value(number),
        orientation: value(orientation),
        live: fixed(boolean),
        on_change: fixed(callback),
    },
    check: needs_input('value', 'on_change'),
    build(bp, mount) {
        const widget = mount.widget('scale', {
            'adjustment.step_increment': 1,
            'adjustment.page_increment': 10,
        });
        const bounds = new Bounds(widget, 'adjustment.lower', 'adjustment.upper', 100);
        const grip = { wanted: 0, held: false };
        const show = () => {
            if (!grip.held && !settle.waiting()) {
                widget.set('adjustment.value', bounds.clamp(grip.wanted));
            }
        };
        const settle = settling(show);
        // The step is kept here too, so a move snaps without reading GTK back.
        const step = { size: 1 };
        bind_range(bounds, step, bp, mount, show);
        bind_prop(bp, 'value', mount, (v) => {
            // A level that doesn't apply (`null`) shows as the lower end.
            grip.wanted = v ?? -Infinity;
            settle.arrived();
            show();
        });
        bind_props(widget, bp, mount, { orientation: 'orientation' });
        const set = input_of(bp, 'value', 'on_change', mount);
        const changes = bp.props.live === false ? on_release(set) : live(set);
        bind_gestures(widget, mount, { grip, changes, settle, bounds, step, show });
        return apply_common(widget, bp, mount);
    },
});

/**
 * Holding the slider and moving it: what the user's moves set, and when the value the service
 * reports may show again.
 *
 * @param {import('../runtime/widget.js').Widget} widget
 * @param {import('../runtime/mount.js').Mount} mount
 * @param {{ grip: { held: boolean }, changes: Changes, settle: ReturnType<typeof settling>,
 *   bounds: Bounds, step: { size: number }, show: () => void }} state
 */
function bind_gestures(widget, mount, { grip, changes, settle, bounds, step, show }) {
    mount.on(widget, 'hold', (down) => {
        grip.held = down;
        changes.hold(down);
        settle.hold(down);
        show();
    });
    mount.on(widget, 'change', (v) => {
        if (grip.held) settle.moved();
        changes.move(
            snapped(v, bounds.min, Math.max(bounds.min, bounds.max), step.size),
            grip.held,
        );
    });
}

/**
 * What the user's moves set.
 *
 * @typedef {{ move: (v: number, held: boolean) => void, hold: (down: boolean) => void }} Changes
 */

/**
 * Each move, throttled.
 *
 * @param {(v: number) => unknown} set
 * @returns {Changes}
 */
function live(set) {
    const changed = throttle(set);
    return { move: (v) => changed(v), hold: () => {} };
}

/**
 * The last move of a drag, once the pointer lets go; a move with nothing held (a scroll, a key)
 * at once.
 *
 * @param {(v: number) => unknown} set
 * @returns {Changes}
 */
export function on_release(set) {
    /** @type {{ v: number } | null} */
    let last = null;
    return {
        move(v, held) {
            if (held) last = { v };
            else set(v);
        },
        hold(down) {
            if (down || !last) return;
            set(last.v);
            last = null;
        },
    };
}

/**
 * After a drag, the slider stays where it was let go until the signal next changes, so a slow
 * service (a monitor over DDC/CI takes a second or two) doesn't show the old value meanwhile; if
 * nothing arrives in SETTLE_MS (the write was refused or changed nothing), `show()` puts the
 * signal's value back.
 *
 * @param {() => void} show
 * @param {number} [ms]
 */
export function settling(show, ms = SETTLE_MS) {
    let moved = false;
    /** @type {ReturnType<typeof setTimeout> | null} */
    let timer = null;
    const stop = () => {
        if (timer !== null) clearTimeout(timer);
        timer = null;
    };
    current_owner().on_cleanup(stop);
    return {
        waiting: () => timer !== null,
        moved: () => {
            moved = true;
        },
        arrived: stop,
        /** @param {boolean} down */
        hold(down) {
            stop();
            if (!down && moved) {
                timer = setTimeout(() => {
                    timer = null;
                    show();
                }, ms);
            }
            moved = false;
        },
    };
}

/**
 * `min`, `max` and `step` onto the scale's adjustment, then `show()`, since GTK clamps the value
 * to the range.
 *
 * @param {Bounds} bounds
 * @param {{ size: number }} step updated with the scale's `step_increment`
 * @param {import('../runtime/blueprint.js').Blueprint} bp
 * @param {import('../runtime/mount.js').Mount} mount
 * @param {() => void} show
 */
function bind_range(bounds, step, bp, mount, show) {
    bounds.bind(bp, mount, show);
    bind_prop(bp, 'step', mount, (v) => {
        if (v <= 0) return;
        step.size = v;
        bounds.widget.set('adjustment.step_increment', v);
        bounds.widget.set('adjustment.page_increment', v * 10);
    });
}

/**
 * `v` rounded to `step` from `low`, kept within `low` and `high`.
 *
 * @param {number} v
 * @param {number} low
 * @param {number} high
 * @param {number} step
 */
export function snapped(v, low, high, step) {
    const n = step > 0 ? low + Math.round((v - low) / step) * step : v;
    // Rounded so steps of 0.1 give 0.3, not 0.30000000000000004.
    return Math.min(Math.max(Number(n.toFixed(10)), low), high);
}

/**
 * `fn` called at once, then at most every THROTTLE_MS with the latest value; stops with the
 * current owner.
 *
 * @param {(v: number) => void} fn
 * @returns {(v: number) => void}
 */
export function throttle(fn) {
    /** @type {ReturnType<typeof setTimeout> | null} */
    let timer = null;
    /** @type {{ v: number } | null} */
    let pending = null;
    const wait = () => {
        timer = setTimeout(() => {
            timer = null;
            if (!pending) return;
            fn(pending.v);
            pending = null;
            wait();
        }, THROTTLE_MS);
    };
    current_owner().on_cleanup(() => {
        if (timer !== null) clearTimeout(timer);
    });
    return (v) => {
        if (timer !== null) {
            pending = { v };
            return;
        }
        fn(v);
        wait();
    };
}
