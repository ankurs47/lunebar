// `w.strip` (widgets.md, "Parts"): the bar's row of selectable buttons: workspaces, the taskbar,
// the tray. The buttons take the one `selected` state and `urgent`; the strip's class is what a
// theme styles, reading the module and group variables.
import { callback } from '../../checks.js';
import { row } from '../box.js';
import { define_widget } from '../define.js';
import { each, key_check, list as list_check } from '../each.js';

/** `w.strip(items, row, { key })`. */
export const strip = define_widget('strip', {
    content: [list_check, callback],
    options: { key: key_check },
    fixed: [1, 'key'],
    render([items, row_fn], { key }) {
        return row([each(items, row_fn, { key })]);
    },
});
