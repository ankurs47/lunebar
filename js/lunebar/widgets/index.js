// The widget primitives as `w` (widgets.md). The second set comes with #36.

import { column, row } from './box.js';
import { match, show } from './branch.js';
import { button } from './button.js';
import { each } from './each.js';
import { group } from './group.js';
import { icon } from './icon.js';
import { image } from './image.js';
import { label } from './label.js';

/** The widget primitives: `w.row`, `w.label`, `w.each`, ... (widgets.md). */
export const w = Object.freeze({
    row,
    column,
    group,
    label,
    icon,
    image,
    button,
    each,
    show,
    match,
});
