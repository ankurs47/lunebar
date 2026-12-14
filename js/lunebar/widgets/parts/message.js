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
import { text_label } from './text.js';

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
        on_click: handler,
        sensitive: boolean,
    },
    fixed: ['key', 'dismiss', 'on_click'],
    render(
        _,
        { icon: lead_icon, title, body, time, source, actions, key, dismiss, on_click, sensitive },
    ) {
        const texts = column(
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
        return column([
            row([
                button(
                    row([
                        lead_icon !== undefined &&
                            icon_widget(lead_icon, { class: 'icon', valign: 'start' }),
                        texts,
                    ]),
                    { class: 'open', hexpand: true, on_click },
                ),
                dismiss !== undefined &&
                    button(icon_widget(icon.close), {
                        class: 'dismiss',
                        valign: 'start',
                        tooltip: 'Dismiss',
                        on_click: dismiss,
                    }),
            ]),
            actions !== undefined && action_row(actions, key, sensitive),
        ]);
    },
});

/**
 * The row of a message's actions: a button each, hidden while there are none.
 *
 * @param {unknown} actions
 * @param {unknown} key
 * @param {unknown} sensitive
 */
function action_row(actions, key, sensitive) {
    const usable = /** @type {boolean | (() => boolean) | undefined} */ (sensitive);
    const one = (/** @type {Record<string, any>} */ fields) =>
        button(() => String(fields.label.get()), {
            class: 'action',
            sensitive: usable,
            on_click: () => fields.run(),
        });
    const list = as_signal(actions);
    return row([each(actions, one, { key: /** @type {any} */ (key) })], {
        class: 'actions',
        visible: () => list.get().length > 0,
    });
}
