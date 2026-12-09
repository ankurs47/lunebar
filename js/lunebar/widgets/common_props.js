// The common props every widget primitive takes (widgets.md, "Common props"), as descriptors. A
// leaf module: primitives spread these into their own props at load, so it imports nothing that
// leads back to them.

import { boolean, callback, classes_of, handler, name, number, one_of, text } from '../checks.js';
import { check_dropdown } from './dropdown.js';
import { fixed, is_dynamic, value } from './props.js';
import { check_status } from './status.js';

const ALIGN = /** @type {const} */ (['start', 'center', 'end', 'fill']);

/** The props every primitive takes, by name. */
export const COMMON_PROPS = {
    name: fixed(name),
    // A list may hold string signals and functions: `['card', q.trend, { problem }]`.
    class: value(classes_of(is_dynamic)),
    id: fixed(name),
    visible: value(boolean),
    tooltip: value(text),
    tooltip_markup: value(text),
    sensitive: value(boolean),
    hexpand: value(boolean),
    vexpand: value(boolean),
    halign: value(one_of(...ALIGN)),
    valign: value(one_of(...ALIGN)),
    span: value(number),
    on_click: fixed(handler),
    on_right_click: fixed(handler),
    on_middle_click: fixed(handler),
    on_scroll: fixed(callback),
    on_hover: fixed(callback),
    dropdown: fixed(check_dropdown),
    status: fixed(check_status),
};
