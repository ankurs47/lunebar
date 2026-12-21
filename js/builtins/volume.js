// `w.volume` (builtins.md): the output's level as an icon and percent, and the microphone's beside
// it while an app records (or always, or never). A middle click mutes the part clicked, scrolling
// changes it, both straight through `svc.audio` with no OSD; a click opens the mixer. Hidden while
// the audio server doesn't answer.

import { check, format, icon, w } from '../lunebar/api.js';
import { max_of, mixer } from './mixer.js';
import { service_of, service_with } from './source.js';

/**
 * @typedef {import('../lunebar/services/svc.js').AudioService} AudioService
 * @typedef {import('../lunebar/services/svc.js').Writable} Writable
 *
 * @typedef {object} Part one of the widget's two halves
 * @property {'output' | 'mic'} kind its class
 * @property {() => import('../lunebar/icons/icon.js').IconRef | string | null} shown its icon
 * @property {Writable} level
 * @property {Writable} muted
 * @property {() => boolean} [visible]
 */

/** @param {unknown} v */
const mic_option = (v) =>
    v === 'recording' || typeof v === 'boolean' ? null : "'recording', true or false";

/** `w.volume({ scroll_step, mic, percent, streams, inputs, source })`. */
export const volume = w.define('volume', {
    options: {
        scroll_step: check.positive,
        mic: mic_option,
        percent: check.boolean,
        streams: check.boolean,
        inputs: check.boolean,
        source: service_with('volume'),
    },
    fixed: ['scroll_step', 'mic', 'percent', 'streams', 'inputs', 'source'],
    render(_, { scroll_step = 5, mic = 'recording', percent = true, streams, inputs, source }) {
        const audio = /** @type {AudioService} */ (service_of(source, 'audio'));
        // Read only where the mic shows, so `mic: false` never runs the streams feed.
        const recording = () => audio.recordings.get().length > 0;
        const parts = [output(audio)];
        if (mic !== false) parts.push(microphone(audio, mic === true ? () => true : recording));
        // State classes as hooks; the look is each part's emphasis and the mic's tone.
        const states = {
            mic_muted: audio.mic_muted,
            recording: mic !== false ? recording : false,
        };
        const max = max_of(audio);
        return w.row(
            parts.map((p) => level_part(p, max, scroll_step, percent, recording)),
            {
                class: states,
                visible: audio.available,
                dropdown: w.dropdown(() => mixer({ streams, inputs, source })),
            },
        );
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
 * to change the level. Muted, the part dims; the mic reads danger while an app records, unless
 * muted: muted wins.
 *
 * @param {Part} part
 * @param {import('../lunebar/reactive/signal.js').Signal | number} max the highest level a scroll reaches
 * @param {number} step
 * @param {boolean} percent
 * @param {() => boolean} recording whether an app is recording
 */
function level_part({ kind, shown, level, muted, visible }, max, step, percent, recording) {
    const mic = kind === 'mic';
    const tooltip = {
        title: mic ? 'Microphone' : 'Volume',
        detail: () => (muted.get() ? 'muted' : format.percent(level.get())),
        hints: {
            click: 'open the mixer',
            middle_click: () => (muted.get() ? 'unmute' : 'mute'),
            scroll: 'change it',
        },
    };
    const alert = () => mic && recording() && !muted.get();
    // The level is a percent of 100 even where scrolling goes past it, so not the meter's
    // `'percent'`, which is of `max`. `value_chars` keeps room for "100%", so the part holds
    // its width as the level changes.
    return w.meter(shown, level, {
        format: percent && format.percent,
        value_chars: percent ? 4 : undefined,
        max,
        step,
        class: kind,
        emphasis: () => (muted.get() ? 'muted' : null),
        tone: () => (alert() ? 'danger' : null),
        variant: () => (alert() ? 'plain' : null),
        tooltip,
        ...(visible ? { visible } : {}),
        on_middle_click: () => muted.set(!muted.peek()),
    });
}
