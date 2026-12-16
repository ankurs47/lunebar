// `w.item` (widgets.md, "Parts"): a list's row: a lead (an icon, or a check or radio mark), the
// title over the subtitle, and anything trailing (a figure, chip, switch, chevron, buttons, a
// graph); selected, busy and error states; expandable with a revealed body.
import { boolean, handler, one_of, text } from '../../checks.js';
import { icon } from '../../icons/icon.js';
import { column, row } from '../box.js';
import { any_button } from '../button.js';
import { tone_check } from '../common_props.js';
import { define_widget } from '../define.js';
import { icon_check, icon as icon_widget } from '../icon.js';
import { revealer } from '../revealer.js';
import { spinner } from '../spinner.js';
import { reason_of } from '../status.js';
import { child, current, text_label } from './text.js';

/** @type {import('../../checks.js').Check} */
const error_check = (v) =>
    v == null || typeof v === 'string' || v instanceof Error ? null : 'an error or text';

/**
 * @typedef {string | import('../../signal.js').Signal<string | null> | (() => string | null)
 *   | null | undefined} Tone
 */

/** @type {import('../../checks.js').Check} */
const mark_check = one_of('check', 'radio');

/** How many characters of a title or subtitle show before it's cut with "…". */
const MAX_CHARS = 40;

/**
 * `w.item({ icon, mark, checked, title, subtitle, trailing, selected, busy, error, expanded,
 * body, on_click, sensitive })`; its `tone` reaches its lead and title.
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
            tone: tone_check,
        },
        fixed: ['trailing', 'body', 'on_click'],
        render(_, options) {
            const { icon: lead_icon, mark, checked, title, subtitle, trailing } = options;
            const busy = state_of(options, 'busy');
            const selected = state_of(options, 'selected');
            const expanded = state_of(options, 'expanded');
            return column(
                [
                    any_button(
                        row([
                            lead(lead_icon, mark, checked, options.tone),
                            titles(title, subtitle, options.tone),
                            spinner(true, { visible: busy }),
                            trailing,
                        ]),
                        {
                            on_click: options.on_click,
                            sensitive: options.sensitive ?? (() => !busy()),
                        },
                    ),
                    options.body !== undefined &&
                        revealer(expanded, options.body, { class: 'body' }),
                    options.error !== undefined && error_line(options.error),
                ],
                { class: { busy, selected, expanded } },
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
 * An option read now, tracked.
 *
 * @param {Record<string, unknown>} options
 * @param {string} key
 */
function state_of(options, key) {
    return () => current(options[key]) === true;
}

/**
 * The lead: a check that shows while checked, a radio that shows either way, else the icon.
 *
 * @param {unknown} lead_icon
 * @param {unknown} mark
 * @param {unknown} checked
 * @param {Tone} tone
 */
function lead(lead_icon, mark, checked, tone) {
    if (mark === 'check') {
        const on = () => current(checked) === true;
        return icon_widget(icon.check, { class: 'lead mark check', tone, visible: on });
    }
    if (mark === 'radio') {
        const on = () => (current(checked) === true ? icon.radio_on : icon.radio_off);
        return icon_widget(on, { class: 'lead mark radio', tone });
    }
    return (
        lead_icon !== undefined &&
        icon_widget(
            /** @type {import('../../icons/icon.js').IconRef | string | null} w.icon checks it */ (
                lead_icon
            ),
            { class: 'lead', tone },
        )
    );
}

/**
 * The title over the subtitle, cut with "…" rather than widening the row; the title takes the
 * row's tone.
 *
 * @param {unknown} title
 * @param {unknown} subtitle
 * @param {Tone} tone
 */
function titles(title, subtitle, tone) {
    const cut = { max_chars: MAX_CHARS };
    return column(
        [text_label(title, 'title', { ...cut, tone }), text_label(subtitle, 'subtitle', cut)],
        {
            class: 'titles',
            hexpand: true,
            valign: 'center',
        },
    );
}

/** @param {unknown} error */
function error_line(error) {
    return text_label(() => error_text(current(error)), 'error', { wrap: true });
}

/**
 * An error as its line shows it: its `reason`, else its message; text as it is.
 *
 * @param {unknown} e
 */
function error_text(e) {
    return e instanceof Error ? reason_of(e) : /** @type {string | null | undefined} */ (e);
}
