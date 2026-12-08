// `w.slider`: a draggable value, as a GtkScale (widgets.md, "Inputs are controlled"). It shows its
// `value` signal; moving it calls `on_change` with the value snapped to `step`, at most every 50 ms,
// and it follows the signal once the service confirms. While the pointer holds it, incoming values
// are ignored so it doesn't jump under the pointer.

import { callback, number, orientation } from '../checks.js';
import { current_owner } from '../owner.js';
import { call } from '../task.js';
import { bind_prop, bind_props } from './bind.js';
import { define } from './blueprint.js';
import { Bounds } from './bounds.js';
import { apply_common } from './common.js';
import { COMMON_PROPS } from './common_props.js';
import { fixed, value } from './props.js';
import { Widget } from './widget.js';

const THROTTLE_MS = 50;

/** `w.slider(value, { min, max, step, orientation, on_change })`; 0 to 100 in steps of 1 by default. */
export const slider = define({
    type: 'slider',
    content: ['value'],
    props: {
        ...COMMON_PROPS,
        value: value(number),
        min: value(number),
        max: value(number),
        step: value(number),
        orientation: value(orientation),
        on_change: fixed(callback),
    },
    build(bp, mount) {
        const widget = new Widget('scale', {
            'adjustment.step_increment': 1,
            'adjustment.page_increment': 10,
        });
        const bounds = new Bounds(widget, 'adjustment.lower', 'adjustment.upper', 100);
        let wanted = 0;
        let held = false;
        const show = () => {
            if (!held) widget.set('adjustment.value', bounds.clamp(wanted));
        };
        bind_range(bounds, bp, mount, show);
        bind_prop(bp, 'value', mount, (v) => {
            wanted = v;
            show();
        });
        bind_props(widget, bp, mount, { orientation: 'orientation' });
        // Let go, it shows the signal again: what changed meanwhile, or the drag undone if refused.
        widget.on('hold', (down) => {
            held = down;
            show();
        });
        const on_change = bp.props.on_change;
        if (typeof on_change === 'function') {
            const changed = throttle((/** @type {number} */ v) =>
                call(mount.owner, 'w.slider on_change', on_change, v),
            );
            widget.on('change', (v) => changed(snap(v, widget)));
        }
        apply_common(widget, bp, mount);
        return widget;
    },
});

/**
 * `min`, `max` and `step` onto the scale's adjustment, then `show()`, since GTK clamps the value
 * to the range.
 *
 * @param {Bounds} bounds
 * @param {import('./blueprint.js').Blueprint} bp
 * @param {import('./mount.js').Mount} mount
 * @param {() => void} show
 */
function bind_range(bounds, bp, mount, show) {
    bind_prop(bp, 'min', mount, (v) => {
        bounds.set_min(v);
        show();
    });
    bind_prop(bp, 'max', mount, (v) => {
        bounds.set_max(v);
        show();
    });
    bind_prop(bp, 'step', mount, (v) => {
        if (v <= 0) return;
        bounds.widget.set('adjustment.step_increment', v);
        bounds.widget.set('adjustment.page_increment', v * 10);
    });
}

/**
 * `v` rounded to the scale's step from its lower end.
 *
 * @param {number} v
 * @param {Widget} scale
 */
function snap(v, scale) {
    const [low, high, step] = ['lower', 'upper', 'step_increment'].map((p) =>
        scale.get(`adjustment.${p}`),
    );
    return snapped(v, low, high, step);
}

/**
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
