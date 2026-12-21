// `w.level` (widgets.md, "Parts"): a mute button, a name over a slider, and the percent: a mixer
// row. The slider sets the writable value; the button toggles a writable `muted`, and without one
// the icon is a plain badge.

import { percent } from '../../helpers/format.js';
import { is_writable } from '../../reactive/signal.js';
import { boolean, number, text } from '../../validate/checks.js';
import { column, row } from '../primitives/box.js';
import { button } from '../primitives/button.js';
import { icon_check, icon as icon_widget } from '../primitives/icon.js';
import { label } from '../primitives/label.js';
import { slider } from '../primitives/slider.js';
import { define_widget } from '../runtime/define.js';
import { current, text_label } from './text.js';

/** @type {import('../../validate/checks.js').Check} */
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
                badge(icon, on_click, is_muted),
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
 * The icon in its badge: a button that mutes and unmutes when `muted` is writable, else a plain
 * icon, so a level that can't be muted (a brightness) doesn't look clickable.
 *
 * @param {unknown} glyph
 * @param {(() => void) | undefined} on_click
 * @param {() => boolean} is_muted
 */
function badge(glyph, on_click, is_muted) {
    const image =
        /** @type {import('../../icons/icon.js').IconRef | string | null} w.icon checks it */ (
            glyph ?? null
        );
    if (on_click === undefined) return icon_widget(image, { class: 'mute', valign: 'center' });
    return button(icon_widget(image), {
        class: 'mute',
        valign: 'center',
        tooltip: () => (is_muted() ? 'Unmute' : 'Mute'),
        on_click,
    });
}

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
