// `w.message` (widgets.md, "Parts"): a notification's card: the icon, the title with its time,
// the body, the source, a row of actions, and a dismiss button; its urgency is its tone. The
// main area clicks for the default action.
import { boolean, handler, text } from '../../checks.js';
import { icon } from '../../icons/icon.js';
import { as_signal } from '../../signal.js';
import { column, row } from '../box.js';
import { button } from '../button.js';
import { define_widget } from '../define.js';
import { each, key_check, list as list_check } from '../each.js';
import { icon_check, icon as icon_widget } from '../icon.js';
import { current, text_label } from './text.js';

/** `w.message({ icon, title, body, time, source, actions, dismiss, on_click, sensitive })`. */
export const message = define_widget('message', {
    options: {
        icon: icon_check,
        title: text,
        body: text,
        time: text,
        source: text,
        actions: list_check,
        key: key_check,
        dismiss: handler,
        dismissable: boolean,
        on_click: handler,
        sensitive: boolean,
    },
    fixed: ['key', 'dismiss', 'on_click'],
    render(
        _,
        {
            icon,
            title,
            body,
            time,
            source,
            actions,
            key,
            dismiss,
            dismissable,
            on_click,
            sensitive,
        },
    ) {
        const texts = message_texts(title, body, time, source);
        return column([
            open_row(icon, texts, on_click, dismiss, dismissable),
            actions !== undefined && action_row(actions, key, sensitive),
        ]);
    },
});

/**
 * The card's main row: the icon and the texts in a flat button for the default action, the
 * dismiss button at its end.
 *
 * @param {unknown} lead_icon a reactive icon reference or name, as `w.icon` takes
 * @param {import('../blueprint.js').Child} texts the texts column
 * @param {((...args: any[]) => unknown) | undefined} on_click
 * @param {((...args: any[]) => unknown) | undefined} dismiss
 * @param {boolean | import('../../signal.js').Signal<boolean> | (() => boolean) | undefined}
 *   dismissable
 */
function open_row(lead_icon, texts, on_click, dismiss, dismissable) {
    const dismiss_on = () => {
        const can = current(dismissable);
        return can === undefined || can === true;
    };
    return row([
        button(
            row([
                lead_icon !== undefined &&
                    icon_widget(
                        /** @type {import('../../icons/icon.js').IconRef | string | null} */ (
                            lead_icon
                        ),
                        { class: 'icon', valign: 'start' },
                    ),
                texts,
            ]),
            { class: 'open', hexpand: true, on_click },
        ),
        dismiss !== undefined &&
            button(icon_widget(icon.close), {
                class: 'dismiss',
                valign: 'start',
                tooltip: 'Dismiss',
                visible: dismiss_on,
                on_click: dismiss,
            }),
    ]);
}

/**
 * The title over the body, the time at the title's end, the source under them.
 *
 * @param {unknown} title
 * @param {unknown} body
 * @param {unknown} time
 * @param {unknown} source
 */
function message_texts(title, body, time, source) {
    return column(
        [
            row(
                [
                    text_label(title, 'title', { wrap: true, hexpand: true }),
                    text_label(time, 'time', { valign: 'start' }),
                ],
                { class: 'line' },
            ),
            text_label(body, 'body', { wrap: true }),
            text_label(source, 'source'),
        ],
        { hexpand: true, valign: 'start' },
    );
}

/**
 * The row of a message's actions: a button each, hidden while there are none.
 *
 * @param {Record<string, any>[] | import('../../signal.js').Signal<Record<string, any>[]>
 *   | (() => Record<string, any>[]) | undefined} actions
 * @param {string | ((item: unknown, index: number) => unknown) | undefined} key
 * @param {boolean | import('../../signal.js').Signal<boolean> | (() => boolean) | undefined}
 *   sensitive
 */
function action_row(actions, key, sensitive) {
    const one = (/** @type {Record<string, any>} w.each's fields of an action */ fields) =>
        button(() => String(fields.label.get()), {
            class: 'action',
            sensitive,
            tooltip: () => action_tooltip(fields),
            on_click: () => fields.run(),
        });
    const given = actions ?? [];
    const list = as_signal(given);
    // An action's identity is its `key` field; `id` is `w.each`'s default, which would match rows
    // by position instead.
    return row([each(given, one, { key: key ?? 'key' })], {
        class: 'actions',
        visible: () => list.get().length > 0,
    });
}

/**
 * An action's tooltip: what the item's `tooltip` reads now, a method called or a field's value.
 *
 * @param {Record<string, any>} fields
 */
function action_tooltip(fields) {
    const t = fields.tooltip;
    const v = typeof t === 'function' ? t() : t.get();
    return v ?? null;
}
