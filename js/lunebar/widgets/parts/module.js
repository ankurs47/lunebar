// `w.module` (widgets.md, "Parts"): the bar's unit: an icon and text, optionally a small graph
// or bar, on the module surface (theming.md, `--module-*`). Every bar child is one; a user's own
// bar widget builds on it, and the behaviour widgets (meter, counter, toggle, cycle) are written
// with it.
import { row } from '../box.js';
import { define_widget } from '../define.js';
import { child } from './text.js';

/** `w.module(children)`: a row on the module surface. */
export const module_widget = define_widget('module', {
    content: [child],
    options: {},
    fixed: [0],
    render([children]) {
        return row(Array.isArray(children) ? children : [children]);
    },
});
