// `w.item` (widgets.md, "Parts"): a list's row: a lead (an icon, a check or radio mark, or a
// widget), the title over the subtitle, and anything trailing (a figure, chip, switch, icon
// buttons, a graph); selected, busy and error states; expandable with a revealed body. A button
// with `on_click`, else a plain box, so a row that does nothing doesn't look clickable.

import { icon } from '../../icons/icon.js';
import { boolean, handler, number, one_of, text } from '../../validate/checks.js';
import { column, row } from '../primitives/box.js';
import { button } from '../primitives/button.js';
import { icon_check, icon as icon_widget } from '../primitives/icon.js';
import { revealer } from '../primitives/revealer.js';
import { spinner } from '../primitives/spinner.js';
import { Blueprint } from '../runtime/blueprint.js';
import { tone_check } from '../runtime/common_props.js';
import { check_confirm } from '../runtime/confirm.js';
import { define_widget } from '../runtime/define.js';
import { is_dynamic } from '../runtime/props.js';
import { reason_of } from '../runtime/status.js';
import { collapsing } from './collapsing.js';
import { child, current, text_label } from './text.js';

/** @type {import('../../validate/checks.js').Check} */
const error_check = (v) =>
    v == null || typeof v === 'string' || v instanceof Error ? null : 'an error or text';

/**
 * @typedef {string | import('../../reactive/signal.js').Signal<string | null> | (() => string | null)
 *   | null | undefined} Tone
 */

/** @type {import('../../validate/checks.js').Check} */
const mark_check = one_of('check', 'radio');

/** @type {import('../../validate/checks.js').Check} */
const lead_check = (v) => (v instanceof Blueprint ? null : 'a widget');

/** How many characters of a title or subtitle show, by default, before it's cut with "…". */
const MAX_CHARS = 40;

/**
 * `w.item({ icon, mark, checked, lead, title, subtitle, max_chars, trailing, selected, busy,
 * error, expanded, body, on_click, confirm, sensitive, tone })`; its `tone` is its root's, and
 * reaches its lead and title.
 */
export const item = define_widget(
    'item',
    {
        options: {
            icon: icon_check,
            mark: mark_check,
            checked: boolean,
            lead: lead_check,
            title: text,
            subtitle: text,
            max_chars: number,
            trailing: child,
            selected: boolean,
            busy: boolean,
            error: error_check,
            expanded: boolean,
            body: child,
            on_click: handler,
            confirm: check_confirm,
            sensitive: boolean,
            tone: tone_check,
        },
        // The kind of lead is chosen once, so `mark` is fixed; `checked` stays reactive.
        fixed: ['mark', 'lead', 'trailing', 'body', 'on_click', 'confirm'],
        render(_, options) {
            const busy = state_of(options, 'busy');
            const selected = state_of(options, 'selected');
            const expanded = state_of(options, 'expanded');
            return column(
                [
                    entry(options, busy),
                    options.body !== undefined &&
                        revealer(expanded, options.body, { class: 'body' }),
                    options.error !== undefined && error_line(options.error),
                ],
                { class: { busy, selected, expanded }, tone: options.tone },
            );
        },
    },
    { check: check_item },
);

/**
 * What an item's options must be together: one lead, and `confirm` only with `on_click`.
 *
 * @param {unknown[]} _content
 * @param {Record<string, unknown>} options
 */
function check_item(_content, options) {
    const leads = ['icon', 'mark', 'lead'].filter((k) => options[k] !== undefined);
    if (leads.length > 1) return 'give one of icon, mark and lead';
    if (options.confirm !== undefined && options.on_click === undefined) {
        return "'confirm' needs on_click";
    }
    return null;
}

/**
 * The row itself: the lead, the titles, the busy spinner and the trailing slot, in a button that
 * runs `on_click` (through `confirm` when given), else in a box. Its tooltip is the full text
 * while the titles are cut.
 *
 * @param {Record<string, any>} options
 * @param {() => boolean} busy
 */
function entry(options, busy) {
    const { title, subtitle, trailing, on_click, confirm } = options;
    const max = () => current(options.max_chars) ?? MAX_CHARS;
    const parts = [
        lead(options),
        titles(title, subtitle, max, options.tone),
        spinner(true, { visible: busy }),
        // Hidden while all it holds is, so an empty detail leaves no gap.
        trailing !== undefined &&
            collapsing([trailing], { class: 'trailing', horizontal: true, valign: 'center' }),
    ];
    const props = {
        class: 'line',
        sensitive: options.sensitive ?? (() => !busy()),
        tooltip: () => cut_text([current(title), current(subtitle)], max()),
    };
    if (on_click === undefined) return row(parts, props);
    return button(row(parts), {
        ...props,
        on_click,
        ...(confirm === undefined ? {} : { confirm }),
    });
}

/**
 * The texts, a line each, when any is longer than `max`; else null.
 *
 * @param {unknown[]} texts
 * @param {number} max
 */
function cut_text(texts, max) {
    const shown = texts.filter((t) => t != null && t !== false && t !== '').map(String);
    return max > 0 && shown.some((t) => t.length > max) ? shown.join('\n') : null;
}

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
 * The lead: a check, laid out either way so checked and unchecked rows align; a radio; the icon;
 * or the given widget.
 *
 * @param {Record<string, any>} options
 */
function lead({ icon: lead_icon, mark, checked, lead: widget, tone }) {
    const on = () => current(checked) === true;
    if (mark === 'check') {
        return icon_widget(icon.check, {
            class: ['lead', 'mark', 'check', { unchecked: () => !on() }],
            tone,
        });
    }
    if (mark === 'radio') {
        const glyph = () => (on() ? icon.radio_on : icon.radio_off);
        return icon_widget(glyph, { class: 'lead mark radio', tone });
    }
    if (widget !== undefined) return row([widget], { class: 'lead', valign: 'center' });
    return (
        lead_icon != null &&
        icon_widget(
            /** @type {import('../../icons/icon.js').IconRef | string | null} w.icon checks it */ (
                lead_icon
            ),
            // A reactive icon's `null` hides the lead, leaving no gap.
            { class: 'lead', tone, visible: () => current(lead_icon) != null },
        )
    );
}

/**
 * The title over the subtitle, cut with "…" past `max` characters rather than widening the row;
 * the title takes the row's tone.
 *
 * @param {unknown} title
 * @param {unknown} subtitle
 * @param {() => number} max
 * @param {Tone} tone
 */
function titles(title, subtitle, max, tone) {
    const cut = { max_chars: max };
    return column(
        [text_label(title, 'title', { ...cut, tone }), text_label(subtitle, 'subtitle', cut)],
        {
            class: 'titles',
            hexpand: true,
            valign: 'center',
        },
    );
}

/**
 * The error under the row, hidden while there is none; none at all for a plain `null`.
 *
 * @param {unknown} error
 */
function error_line(error) {
    const shown = is_dynamic(error) ? () => error_text(current(error)) : error_text(error);
    return text_label(shown, 'error', { wrap: true, xalign: 0 });
}

/**
 * An error as its line shows it: its `reason`, else its message; text as it is.
 *
 * @param {unknown} e
 */
function error_text(e) {
    return e instanceof Error ? reason_of(e) : /** @type {string | null | undefined} */ (e);
}
