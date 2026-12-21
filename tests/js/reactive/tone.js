// `bar.tone` (widgets.md, "Common props"): the tone a value has reached, for the `tone` prop.
// Pure logic, so it needs no display; the `tone` prop's classes are tested in widgets.js.

import { state, tone, w } from 'lunebar';
import { assert_eq, run, test, thrown } from '../harness.js';

test('bar.tone: the most severe tone reached, else null', () => {
    const thresholds = { warning: 70, danger: 90 };
    assert_eq(tone(50, thresholds).get(), null);
    assert_eq(tone(80, thresholds).get(), 'warning');
    assert_eq(tone(95, thresholds).get(), 'danger');
    // A reading that doesn't apply reaches no tone: `null <= 10` is true in JS.
    assert_eq(tone(null, thresholds).get(), null);
});

test('bar.tone: below reads low-is-bad, most severe the lowest', () => {
    const thresholds = { warning: 20, danger: 10 };
    assert_eq(tone(25, thresholds, { below: true }).get(), null);
    assert_eq(tone(15, thresholds, { below: true }).get(), 'warning');
    assert_eq(tone(8, thresholds, { below: true }).get(), 'danger');
});

test('bar.tone: a signal of the value follows it', () => {
    const s = state(50);
    const t = tone(s, { warning: 70, danger: 90 });
    assert_eq(t.get(), null);
    s.set(85);
    assert_eq(t.get(), 'warning');
    s.set(95);
    assert_eq(t.get(), 'danger');
});

test('bar.tone: threshold names are tones, values numbers', () => {
    assert_eq(
        thrown(() => tone(50, { bad: 70 })).message.startsWith('bar.tone: the thresholds:'),
        true,
    );
    assert_eq(
        // Past the declared type on purpose: the check is what's under test.
        thrown(() => tone(50, /** @type {any} */ ({ warning: 'x' }))).message.startsWith(
            'bar.tone: the thresholds:',
        ),
        true,
    );
});

test('the closed-set props throw at the call for an unknown name', () => {
    // The props are typed `string` (widgets/common_props.js), but the closed set is checked here.
    assert_eq(
        thrown(() => w.text('x', { tone: 'bad' })).message.startsWith("w.text: 'tone'"),
        true,
    );
    assert_eq(thrown(() => w.text('x', { size: 'xl' })).message.startsWith("w.text: 'size'"), true);
    assert_eq(
        thrown(() => w.button('x', { variant: 'ghosted', on_click: () => {} })).message.startsWith(
            "w.button: 'variant'",
        ),
        true,
    );
});

test('every variant is accepted, ghost included', () => {
    for (const variant of ['plain', 'ghost', 'tinted', 'filled', 'outline']) {
        assert_eq(w.button('x', { variant, on_click: () => {} }).props.variant, variant);
    }
});

test('a null closed-set value is allowed: bar.tone is null between levels', () => {
    assert_eq(w.text('x', { tone: null }).props.tone, null);
    assert_eq(w.text('x', { emphasis: null }).props.emphasis, null);
});

test('the shorthands report errors under their own name and take no role', () => {
    assert_eq(
        thrown(() => w.caption('x', { tone: 'bad' })).message.startsWith("w.caption: 'tone'"),
        true,
    );
    // Past the declared type on purpose: a role given to a shorthand must be refused.
    const role = /** @type {any} */ ({ role: 'note' });
    assert_eq(thrown(() => w.title('x', role)).message.startsWith('w.title:'), true);
});

await run();
