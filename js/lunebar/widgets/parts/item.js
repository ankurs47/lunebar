// `w.item` (widgets.md, "Parts"): a clickable row of a list, with a spinner while its work runs
// and its failure under it.
import { boolean, handler, text } from '../../checks.js';
import { column, row } from '../box.js';
import { button } from '../button.js';
import { define_widget } from '../define.js';
import { icon_check, icon as icon_widget } from '../icon.js';
import { spinner } from '../spinner.js';
import { reason_of } from '../status.js';
import { child, current, text_label } from './text.js';

/** @type {import('../../checks.js').Check} */
const error_check = (v) =>
    v == null || typeof v === 'string' || v instanceof Error ? null : 'an error or text';

/** How many characters of a title or subtitle show before it's cut with "…". */
const MAX_CHARS = 40;

/** `w.item({ icon, title, subtitle, trailing, busy, error, on_click, sensitive })`. */
export const item = define_widget('item', {
    options: {
        icon: icon_check,
        title: text,
        subtitle: text,
        trailing: child,
        busy: boolean,
        error: error_check,
        on_click: handler,
        sensitive: boolean,
    },
    fixed: ['trailing', 'on_click'],
    render(_, { icon, title, subtitle, trailing, busy = false, error, on_click, sensitive }) {
        const is_busy = () => current(busy) === true;
        // A long title (a window's, a network's) ends in "…" rather than widening its dropdown.
        const cut = { max_chars: MAX_CHARS };
        const titles = column(
            [text_label(title, 'title', cut), text_label(subtitle, 'subtitle', cut)],
            {
                class: 'titles',
                hexpand: true,
                valign: 'center',
            },
        );
        const content = row([
            icon !== undefined && icon_widget(icon),
            titles,
            spinner(true, { visible: is_busy }),
            trailing,
        ]);
        return column(
            [
                button(content, { on_click, sensitive: sensitive ?? (() => !is_busy()) }),
                error !== undefined &&
                    text_label(() => error_text(current(error)), 'error', { wrap: true }),
            ],
            { class: { busy: is_busy } },
        );
    },
});

/**
 * An error as its line shows it: its `reason`, else its message; text as it is.
 *
 * @param {unknown} e
 */
function error_text(e) {
    return e instanceof Error ? reason_of(e) : /** @type {string | null | undefined} */ (e);
}
