// Behaviour widgets' logic and option checks, without a display (widgets.md, "Behaviour
// widgets"; #176). How they look on a bar is in behaviour_widgets.js.

import { current_owner, Owner } from 'lunebar:/lunebar/owner.js';
import { activator } from 'lunebar:/lunebar/widgets/actions.js';
import { Mount } from 'lunebar:/lunebar/widgets/mount.js';
import { flip } from 'lunebar:/lunebar/widgets/toggle.js';
import { sleep, state, w } from 'lunebar';
import { assert_eq, run, test, wait } from './harness.js';

/** @param {() => unknown} fn */
function thrown(fn) {
    try {
        fn();
    } catch (e) {
        return /** @type {Error} */ (e).message;
    }
    throw new Error('expected it to throw');
}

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

test('an action runs a function or a command, then closes its dropdown', () => {
    let closed = 0;
    let ran = 0;
    const owner = new Owner(current_owner());
    const dropdown = { close: () => closed++, anchor_owner: owner };
    const activate = activator(new Mount({ owner: new Owner(owner), dropdown }));
    activate({ label: 'Lock', run: () => ran++ });
    activate({ label: 'Nothing', run: ['true'] });
    assert_eq([ran, closed], [1, 2]);
    owner.dispose();
});

test('an action that waits outlives the dropdown it was clicked in', async () => {
    const anchor = new Owner(current_owner());
    const open = new Owner(anchor);
    const activate = activator(
        new Mount({ owner: open, dropdown: { close: () => open.dispose(), anchor_owner: anchor } }),
    );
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

test('options are checked where the widget is made', () => {
    assert_eq(
        thrown(() => w.meter(null, 1, { format: /** @type {any} */ ('kb') })),
        "w.meter: 'format': expected one of 'percent', 'bytes', 'duration', 'celsius', a function or false, got the string \"kb\"",
    );
    assert_eq(
        thrown(() => w.toggle(state(true), { icons: /** @type {any} */ (['a']) })),
        "w.toggle: 'icons': expected two icons, [off, on], got an array",
    );
    assert_eq(
        thrown(() => w.actions(/** @type {any} */ ([{ run: ['x'] }]))),
        "w.actions: 'items': expected a list of { label, run } items, got an array",
    );
    assert_eq(
        thrown(() => w.menu('x', /** @type {any} */ ([{ label: 'No run' }]))),
        "w.menu: 'items': expected a list of { label, run } items, got an array",
    );
    assert_eq(
        thrown(() => w.counter('bell', 0, { hide_zeros: true })),
        "w.counter: 'hide_zeros' is not an option (did you mean 'hide_zero'?)",
    );
});

await run();
