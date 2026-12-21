// The common props every widget primitive takes (widgets.md, "Common props"), as descriptors. A
// leaf module: primitives spread these into their own props at load, so it imports nothing that
// leads back to them.

import {
    boolean,
    callback,
    classes_of,
    handler,
    name,
    number,
    one_of,
    TONES,
    text,
} from '../../validate/checks.js';
import { check_dropdown } from './dropdown.js';
import { fixed, is_dynamic, value } from './props.js';
import { check_status } from './status.js';
import { tooltip_check } from './tooltip.js';

const ALIGN = /** @type {const} */ (['start', 'center', 'end', 'fill']);

/**
 * A common prop's closed set, typed `string` rather than its union: five union props make `w`'s
 * whole type too complex for tsc to represent (TS2590). The set is still checked at the `w.*` call
 * and per value, so an unknown name is an error as before. `null` is none of them, removing the
 * class: what a derived signal gives for "no tone" or "no emphasis" (`bar.tone` between levels).
 *
 * @param {readonly string[]} choices
 * @returns {import('../../validate/checks.js').Check<string | null>}
 */
const closed_set = (choices) => {
    const check = one_of(...choices);
    return (v) => (v == null ? null : check(v));
};

/** The `tone` prop's closed set, for a component that passes its tone to its primitives. */
export const tone_check = closed_set(TONES);

/** The props every primitive takes, by name. */
export const COMMON_PROPS = {
    name: fixed(name),
    // A list may hold string signals and functions: `['card', q.trend, { problem }]`.
    class: value(classes_of(is_dynamic)),
    id: fixed(name),
    // The primitives' closed sets (widgets.md): each value becomes the class `<prop>-<value>`
    // (`.tone-danger`), so `tone` sets `--tone` through base.css, not through JS.
    tone: value(tone_check),
    emphasis: value(closed_set(['strong', 'normal', 'dim', 'muted', 'faint'])),
    variant: value(closed_set(['plain', 'ghost', 'tinted', 'filled', 'outline'])),
    size: value(closed_set(['sm', 'md', 'lg'])),
    surface: value(closed_set(['none', 'panel', 'raised', 'sunken', 'overlay'])),
    visible: value(boolean),
    tooltip: value(tooltip_check),
    tooltip_markup: value(text),
    sensitive: value(boolean),
    hexpand: value(boolean),
    vexpand: value(boolean),
    halign: value(one_of(...ALIGN)),
    valign: value(one_of(...ALIGN)),
    span: value(number),
    min_width: value(number),
    min_height: value(number),
    on_click: fixed(handler),
    on_right_click: fixed(handler),
    on_middle_click: fixed(handler),
    on_scroll: fixed(callback),
    on_hover: fixed(callback),
    dropdown: fixed(check_dropdown),
    status: fixed(check_status),
};
