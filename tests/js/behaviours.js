// Behaviour widgets' logic and option checks, without a display (widgets.md, "Behaviour
// widgets"; #176). How they look on a bar is in behaviour_widgets.js.

import { current_owner, Owner } from 'lunebar:/lunebar/owner.js';
import { activator } from 'lunebar:/lunebar/widgets/actions.js';
import { Mount } from 'lunebar:/lunebar/widgets/mount.js';
import { flip } from 'lunebar:/lunebar/widgets/toggle.js';
import { exec, sleep, state, w } from 'lunebar';
import { assert_eq, run, test, thrown, wait } from './harness.js';

test('a toggle sets a writable signal to its opposite', () => {
    const on = state(false);
    flip(on, undefined).next();
    assert_eq(on.peek(), true);
});

test('a toggle waits for on_toggle, then refreshes a poll', async () => {
    let refreshed = 0;
    const on = Object.assign(state(false), { refresh: () => refreshed++ });
    /** @type {boolean[]} */
    const asked = [];
    const run_flip = flip(on, (next) => {
        asked.push(next);
        return Promise.resolve();
    });
    const step = run_flip.next();
    assert_eq([asked, refreshed], [[true], 0], 'while waiting');
    await step.value;
    run_flip.next();
    assert_eq([on.peek(), refreshed], [false, 1], 'after: the signal is the daemon’s to move');
});

test('a toggle refreshes a poll when on_toggle fails too', () => {
    let refreshed = 0;
    const on = Object.assign(state(false), { refresh: () => refreshed++ });
    const run_flip = flip(on, () => Promise.resolve());
    run_flip.next();
    assert_eq(thrown(() => run_flip.throw(new Error('refused'))).message, 'refused');
    assert_eq(refreshed, 1, 'an async failure');
    const sync = flip(on, () => {
        throw new Error('refused');
    });
    assert_eq(thrown(() => sync.next()).message, 'refused');
    assert_eq(refreshed, 2, 'a synchronous one');
});

test('an action runs a function or a command, then closes its dropdown', () => {
    let closed = 0;
    let ran = 0;
    const owner = new Owner(current_owner());
    const dropdown = { close: () => closed++, anchor_owner: owner, max_height: null };
    const activate = activator(new Mount({ owner: new Owner(owner), dropdown }));
    activate({ label: 'Lock', run: () => ran++ });
    activate({ label: 'Nothing', run: ['true'] });
    assert_eq([ran, closed], [1, 2]);
    owner.dispose();
});

test("a command's signals and functions are read when it runs", async () => {
    const path = `/tmp/lunebar-command-${Math.random().toString(36).slice(2)}`;
    const word = state('old');
    const activate = activator(new Mount({ owner: new Owner(current_owner()) }));
    word.set('new');
    activate({ label: 'Write', run: ['sh', '-c', 'echo "$1" > "$0"', () => path, word] });
    await wait(300);
    assert_eq((await exec(['cat', path])).stdout, 'new');
    await exec(['rm', path]);
});

test('an action that waits outlives the dropdown it was clicked in', async () => {
    const anchor = new Owner(current_owner());
    const open = new Owner(anchor);
    const dropdown = { close: () => open.dispose(), anchor_owner: anchor, max_height: null };
    const activate = activator(new Mount({ owner: open, dropdown }));
    /** @type {string[]} */
    const steps = [];
    activate({
        label: 'Wait',
        run: function* () {
            steps.push('start');
            yield sleep(0.01);
            steps.push('done');
        },
    });
    await wait(50);
    assert_eq(steps, ['start', 'done']);
    anchor.dispose();
});

test('w.toggle and w.cycle need on_toggle or on_change, or a writable signal, at the call', () => {
    assert_eq(
        thrown(() => w.toggle(() => true)).message,
        'w.toggle: give on_toggle, or a writable signal to set',
    );
    assert_eq(
        thrown(() => w.cycle(() => 'a', ['a', 'b'])).message,
        'w.cycle: give on_change, or a writable signal to set',
    );
    assert_eq(w.toggle(() => true, { on_toggle: () => {} }) instanceof Object, true);
    assert_eq(w.cycle(state('a'), ['a', 'b']) instanceof Object, true);
});

test('options are checked where the widget is made', () => {
    assert_eq(
        thrown(() => w.meter(null, 1, { format: /** @type {any} */ ('kb') })).message,
        "w.meter: 'format': expected one of 'percent', 'bytes', 'duration', 'celsius', a function or false, got the string \"kb\"",
    );
    assert_eq(
        thrown(() => w.toggle(state(true), { icons: /** @type {any} */ (['a']) })).message,
        "w.toggle: 'icons': expected two icons, [off, on], got an array",
    );
    assert_eq(
        thrown(() => w.actions(/** @type {any} */ ([{ run: ['x'] }]))).message,
        'w.actions: argument 1: expected a list of { label, run } items, got an array',
    );
    assert_eq(
        thrown(() => w.menu('x', /** @type {any} */ ([{ label: 'No run' }]))).message,
        'w.menu: argument 2: expected a list of { label, run } items, got an array',
    );
    assert_eq(
        // @ts-expect-error: misspelt on purpose
        thrown(() => w.counter('bell', 0, { hide_zeros: true })).message,
        "w.counter: 'hide_zeros' is not an option (did you mean 'hide_zero'?)",
    );
});

await run();
