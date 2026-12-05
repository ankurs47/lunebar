// The widget primitives and the built-in widgets as `w` (widgets.md, builtins.md). The second set
// of primitives comes with #36.

import { clock } from '../builtins/clock.js';
import { workspaces } from '../builtins/workspaces.js';
import { column, row } from './box.js';
import { match, show } from './branch.js';
import { button } from './button.js';
import { dropdown } from './dropdown.js';
import { each } from './each.js';
import { group } from './group.js';
import { icon } from './icon.js';
import { image } from './image.js';
import { label } from './label.js';

/** The widget primitives and built-ins: `w.row`, `w.label`, `w.clock`, ... (widgets.md). */
export const w = Object.freeze({
    clock,
    workspaces,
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
    dropdown,
});
