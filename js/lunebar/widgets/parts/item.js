// `w.item` (widgets.md, "Parts"): a list's row: a lead (an icon, or a check or radio mark), the
// title over the subtitle, and anything trailing (a figure, chip, switch, chevron, buttons, a
// graph); selected, busy and error states; expandable with a revealed body.
import { boolean, handler, one_of, text } from '../../checks.js';
import { icon } from '../../icons/icon.js';
import { column, row } from '../box.js';
import { button } from '../button.js';
import { define_widget } from '../define.js';
import { icon_check, icon as icon_widget } from '../icon.js';
import { revealer } from '../revealer.js';
import { spinner } from '../spinner.js';
import { reason_of } from '../status.js';
import { child, current, text_label } from './text.js';

/** @type {import('../../checks.js').Check} */
const error_check = (v) =>
    v == null || typeof v === 'string' || v instanceof Error ? null : 'an error or text';

/** @type {import('../../checks.js').Check} */
const mark_check = one_of('check', 'radio');

/** How many characters of a title or subtitle show before it's cut with "…". */
const MAX_CHARS = 40;

/**
 * `w.item({ icon, mark, checked, title, subtitle, trailing, selected, busy, error, expanded,
 * body, on_click, sensitive })`.
 */
export const item = define_widget(
    'item',
    {
        options: {
            icon: icon_check,
            mark: mark_check,
            checked: boolean,
            title: text,
            subtitle: text,
            trailing: child,
            selected: boolean,
            busy: boolean,
            error: error_check,
            expanded: boolean,
            body: child,
            on_click: handler,
            sensitive: boolean,
        },
        fixed: ['trailing', 'body', 'on_click'],
        render(
            _,
            {
                icon: lead_icon,
                mark,
                checked,
                title,
                subtitle,
                trailing,
                selected = false,
                busy = false,
                error,
                expanded = false,
                body,
                on_click,
                sensitive,
            },
        ) {
            const is_busy = () => current(busy) === true;
            const is_selected = () => current(selected) === true;
            const is_expanded = () => current(expanded) === true;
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
                lead(lead_icon, mark, checked),
                titles,
                spinner(true, { visible: is_busy }),
                trailing,
            ]);
            return column(
                [
                    button(content, { on_click, sensitive: sensitive ?? (() => !is_busy()) }),
                    body !== undefined && revealer(is_expanded, body, { class: 'body' }),
                    error !== undefined &&
                        text_label(() => error_text(current(error)), 'error', { wrap: true }),
                ],
                { class: { busy: is_busy, selected: is_selected, expanded: is_expanded } },
            );
        },
    },
    {
        check: (_content, { icon: lead_icon, mark }) =>
            lead_icon !== undefined && mark !== undefined
                ? 'give an icon or a mark, not both'
                : null,
    },
);

/**
 * The lead: a check that shows while checked, a radio that shows either way, else the icon.
 *
 * @param {unknown} lead_icon
 * @param {unknown} mark
 * @param {unknown} checked
 */
function lead(lead_icon, mark, checked) {
    if (mark === 'check') {
        const on = () => current(checked) === true;
        return icon_widget(icon.check, { class: 'lead mark check', visible: on });
    }
    if (mark === 'radio') {
        const on = () => (current(checked) === true ? icon.radio_on : icon.radio_off);
        return icon_widget(on, { class: 'lead mark radio' });
    }
    return (
        lead_icon !== undefined &&
        icon_widget(
            /** @type {import('../../icons/icon.js').IconRef | string | null} w.icon checks it */ (
                lead_icon
            ),
            { class: 'lead' },
        )
    );
}

/**
 * An error as its line shows it: its `reason`, else its message; text as it is.
 *
 * @param {unknown} e
 */
function error_text(e) {
    return e instanceof Error ? reason_of(e) : /** @type {string | null | undefined} */ (e);
}
