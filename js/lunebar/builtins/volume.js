// `w.volume` (builtins.md): the output's level as an icon and percent, and the microphone's beside
// it while an app records (or always, or never). A middle click mutes the part clicked, scrolling
// changes it, both straight through `svc.audio` with no OSD; a click opens the mixer. Hidden while
// the audio server doesn't answer.
import { percent as format_percent } from '../format.js';
import { icon } from '../icons/icon.js';
import { Signal } from '../signal.js';
import { svc } from '../svc.js';
import { row } from '../widgets/box.js';
import { dropdown } from '../widgets/dropdown.js';
import { icon as icon_widget } from '../widgets/icon.js';
import { label } from '../widgets/label.js';
import { boolean, fixed, number } from '../widgets/props.js';
import { builtin } from './builtin.js';
import { max_of, mixer } from './mixer.js';
import { service_with } from './windows.js';

/**
 * @typedef {import('../svc.js').AudioService} AudioService
 * @typedef {import('../svc.js').Writable} Writable
 *
 * @typedef {object} Part one of the widget's two halves
 * @property {'output' | 'mic'} kind its class
 * @property {() => unknown} shown its icon
 * @property {Writable} level
 * @property {Writable} muted
 * @property {() => boolean} [visible]
 */

/** @type {import('../widgets/props.js').Check} */
const mic_option = (v) =>
    v === 'recording' || typeof v === 'boolean' ? null : "'recording', true or false";

/** `w.volume({ scroll_step, mic, percent, streams, inputs, source })`. */
export const volume = builtin({
    type: 'volume',
    options: {
        scroll_step: fixed(number),
        mic: fixed(mic_option),
        percent: fixed(boolean),
        streams: fixed(boolean),
        inputs: fixed(boolean),
        source: fixed(service_with('volume')),
    },
    render({ scroll_step = 5, mic = 'recording', percent = true, streams, inputs, source }) {
        const audio = /** @type {AudioService} */ (source ?? svc.audio);
        // Read only where the mic shows, so `mic: false` never runs the streams feed.
        const recording = () => audio.recordings.get().length > 0;
        const parts = [output(audio)];
        if (mic !== false) parts.push(microphone(audio, mic === true ? () => true : recording));
        const states = {
            muted: audio.muted,
            mic_muted: audio.mic_muted,
            recording: mic !== false ? recording : false,
        };
        const max = max_of(audio);
        return {
            child: row(
                parts.map((p) => level_part(p, max, scroll_step, percent)),
                { class: states },
            ),
            props: {
                visible: audio.available,
                dropdown: dropdown(() => mixer({ streams, inputs, source })),
            },
        };
    },
});

/**
 * @param {AudioService} audio
 * @returns {Part}
 */
function output(audio) {
    const shown = () => icon.volume(audio.volume.get(), audio.muted.get());
    return { kind: 'output', shown, level: audio.volume, muted: audio.muted };
}

/**
 * The microphone, shown while there is one and `when()` holds.
 *
 * @param {AudioService} audio
 * @param {() => boolean} when
 * @returns {Part}
 */
function microphone(audio, when) {
    return {
        kind: 'mic',
        shown: () => (audio.mic_muted.get() ? icon.mic_muted : icon.mic),
        level: audio.mic_volume,
        muted: audio.mic_muted,
        visible: () => audio.source.get() !== null && when(),
    };
}

/**
 * One part: its icon and percent, a tooltip saying what it does, middle click to mute, scrolling
 * to change the level.
 *
 * @param {Part} part
 * @param {Signal | number} max
 * @param {number} step
 * @param {boolean} percent
 */
function level_part({ kind, shown, level, muted, visible }, max, step, percent) {
    const what = kind === 'output' ? 'Volume' : 'Microphone';
    const text = () => format_percent(level.get());
    const tooltip = () =>
        `${what} ${muted.get() ? 'muted' : text()} · scroll to change · middle-click to ` +
        (muted.get() ? 'unmute' : 'mute');
    const highest = () => (max instanceof Signal ? max.peek() : max);
    // Left-aligned in the width CSS keeps for "100%", so the widget and its open dropdown don't
    // move as the number changes length.
    const number = label(text, { class: 'percent', xalign: 0 });
    return row([icon_widget(shown), ...(percent ? [number] : [])], {
        class: kind,
        tooltip,
        ...(visible ? { visible } : {}),
        on_middle_click: () => muted.set(!muted.peek()),
        on_scroll: (/** @type {string} */ dir) => {
            const next = stepped(level.peek(), dir, step, highest());
            if (next !== null) level.set(next);
        },
    });
}

/**
 * The level one scroll step from `level`: up and right raise. Null while the level is unknown.
 *
 * @param {number} level
 * @param {string} dir
 * @param {number} step
 * @param {number} max
 */
export function stepped(level, dir, step, max) {
    if (!Number.isFinite(level)) return null;
    const raised = dir === 'up' || dir === 'right';
    // Back onto the step grid, so 47 goes to 50 and 45.
    const next = raised
        ? Math.floor(level / step + 1e-9) * step + step
        : Math.ceil(level / step - 1e-9) * step - step;
    return Math.min(Math.max(next, 0), Math.max(max, 0));
}
