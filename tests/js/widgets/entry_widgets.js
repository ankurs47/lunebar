// `w.entry` (widgets.md) and its keys in a dropdown (dropdowns.md, "Keyboard"): typing sets its
// signal, Enter submits, and where `entry_keys` holds the bar asks for keys only while an entry
// shows in its open dropdown. Needs a display, so it skips (exit 77) without one; run it in
// headless Sway.
import { host } from 'lunebar:/lunebar/core/host.js';
import { Owner } from 'lunebar:/lunebar/reactive/owner.js';
import { build, Mount } from 'lunebar:/lunebar/widgets/runtime/mount.js';
import { dropdown, state, w } from 'lunebar';
import {
    assert_eq,
    needs_display,
    run,
    settle,
    test,
    test_owner,
    thrown,
    until,
    wait,
} from '../harness.js';

needs_display();

/** @typedef {import('lunebar:/lunebar/generated/host_functions.js').Inspected} Tree */

const output = { connector: 'DP-1', make: '', model: '', description: '' };

/**
 * `child` built as on a bar on DP-1, shown in a layer-shell window that closes with the test.
 *
 * @param {any} child
 */
async function mount(child) {
    const owner = new Owner(test_owner());
    const widget = build(child, new Mount({ output, bar: 'main', position: 'top', owner }));
    const window = host.test_window(widget.id);
    test_owner().on_cleanup(() => host.free(window));
    for (let i = 0; i < 100 && !widget.geometry(); i++) await wait(20);
    if (!widget.geometry()) throw new Error('the test window never showed');
    return { widget, mode: () => host.keyboard_mode(widget.id) };
}

/**
 * The handle of the first entry under `widget`, if one is built.
 *
 * @param {number} widget
 */
function entry_in(widget) {
    /** @param {Tree} t @returns {Tree | undefined} */
    const find = (t) => (t.type === 'GtkEntry' ? t : t.children.map(find).find(Boolean));
    return find(host.inspect(widget))?.id ?? null;
}

/** @param {boolean} on */
const entry_keys = (on) => host.fake_service('compositor', { caps: on ? ['entry_keys'] : [] });

test('typing sets a writable text, and the signal shows', async () => {
    const text = state('a');
    /** @type {string[]} */
    const submitted = [];
    const { widget } = await mount(
        w.entry(text, { placeholder: 'Filter', on_submit: (t) => submitted.push(t) }),
    );
    assert_eq(host.get(widget.id, 'text'), 'a');
    assert_eq(host.get(widget.id, 'placeholder_text'), 'Filter');
    widget.emit('input', 'abc');
    assert_eq(text.peek(), 'abc');
    text.set('');
    await settle();
    assert_eq(host.get(widget.id, 'text'), '');
    widget.emit('input', 'x');
    widget.emit('submit');
    assert_eq(submitted, ['x']);
});

test('on_change gets the text; a password hides it', async () => {
    /** @type {string[]} */
    const changes = [];
    const { widget } = await mount(
        w.entry('', { password: true, on_change: (t) => changes.push(t) }),
    );
    assert_eq(host.get(widget.id, 'visibility'), false);
    assert_eq(host.get(widget.id, 'input_purpose'), 'password');
    widget.emit('input', 'pw');
    assert_eq(changes, ['pw']);
});

test('an entry with nothing to set is a config error', () => {
    const { message } = thrown(() => w.entry('fixed'));
    assert_eq(message.includes('give on_change or on_submit'), true, message);
});

test('the bar asks for keys while a dropdown shows an entry, and lets go on close', async () => {
    entry_keys(true);
    const { widget, mode } = await mount(
        w.button('x', { name: 'wifi', dropdown: () => w.entry(state(''), {}) }),
    );
    assert_eq(mode(), 'none');
    dropdown.open('wifi');
    await until(() => mode() === 'on_demand');
    // Headless Sway's seat has no keyboard, so focus itself is checked in nested compositors.
    assert_eq(entry_in(widget.id) !== null, true, 'an entry');
    dropdown.close();
    assert_eq(mode(), 'none');
});

test('a dropdown without an entry leaves the bar at none', async () => {
    entry_keys(true);
    const { mode } = await mount(w.button('x', { name: 'clock', dropdown: () => w.label('hi') }));
    dropdown.open('clock');
    await wait(100);
    assert_eq(mode(), 'none');
    dropdown.close();
});

test('an entry shown later asks for keys, and hiding it lets go while open', async () => {
    entry_keys(true);
    const asking = state(false);
    const { mode } = await mount(
        w.button('x', {
            name: 'wifi',
            dropdown: () => w.column([w.label('Networks'), w.show(asking, w.entry(state('')))]),
        }),
    );
    dropdown.open('wifi');
    await wait(100);
    assert_eq(mode(), 'none');
    asking.set(true);
    await until(() => mode() === 'on_demand');
    asking.set(false);
    await until(() => mode() === 'none');
    dropdown.close();
});

test('without entry_keys the bar stays at none', async () => {
    entry_keys(false);
    const { mode } = await mount(
        w.button('x', { name: 'wifi', dropdown: () => w.entry(state('')) }),
    );
    dropdown.open('wifi');
    await wait(100);
    assert_eq(mode(), 'none');
    dropdown.close();
});

test('switching between two dropdowns with entries keeps the bar asking for keys', async () => {
    entry_keys(true);
    const { mode } = await mount(
        w.row([
            w.button('a', { name: 'first', dropdown: () => w.entry(state('')) }),
            w.button('b', { name: 'second', dropdown: () => w.entry(state('')) }),
        ]),
    );
    dropdown.open('first');
    await until(() => mode() === 'on_demand');
    dropdown.open('second');
    await wait(200);
    assert_eq(mode(), 'on_demand', "the first dropdown closing took the second's keys");
    dropdown.close();
    await until(() => mode() === 'none');
});

await run();
