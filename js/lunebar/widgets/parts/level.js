// `w.level` (widgets.md, "Parts"): a mute button, a name over a slider, and the percent: a mixer
// row. The slider sets the writable value; the button toggles a writable `muted`.
import { boolean, number, text } from '../../checks.js';
import { percent } from '../../format.js';
import { is_writable } from '../../signal.js';
import { column, row } from '../box.js';
import { any_button } from '../button.js';
import { define_widget } from '../define.js';
import { icon_check, icon as icon_widget } from '../icon.js';
import { label } from '../label.js';
import { slider } from '../slider.js';
import { current, text_label } from './text.js';

/** @type {import('../../checks.js').Check} */
export const writable = (v) => (is_writable(v) ? null : 'a writable signal');

/** `w.level(value, { icon, name, subtitle, muted, max, step })`; `max` 100 by default. */
export const level = define_widget('level', {
    content: [writable],
    options: {
        icon: icon_check,
        name: text,
        subtitle: text,
        muted: boolean,
        max: number,
        step: number,
    },
    fixed: [0],
    render([value], { icon, name, subtitle, muted = false, max = 100, step }) {
        const is_muted = () => current(muted) === true;
        const on_click = is_writable(muted) ? () => muted.set(!muted.peek()) : undefined;
        // The value is the percent; `max` only bounds the slider, so a boosted volume reads 150%.
        const shown = () => {
            const v = value.get();
            return typeof v === 'number' ? percent(v) : '';
        };
        return row(
            [
                any_button(icon_widget(icon ?? null), {
                    class: 'mute',
                    on_click,
                    valign: 'center',
                }),
                column([names(name, subtitle), slider(value, { max, step })], {
                    hexpand: true,
                    valign: 'center',
                }),
                label(shown, { class: 'percent', xalign: 1 }),
            ],
            { class: { muted: is_muted } },
        );
    },
});

/**
 * The name, and the subtitle after it, dimmed: an app's name and what it plays. They fill the
 * width the row is given and ellipsize, never widening it, so a mixer stays as wide as its CSS.
 *
 * @param {unknown} name
 * @param {unknown} subtitle
 */
function names(name, subtitle) {
    const cut = { max_chars: 1, hexpand: true };
    return row([text_label(name, 'name', cut), text_label(subtitle, 'subtitle', cut)], {
        class: 'names',
    });
}
