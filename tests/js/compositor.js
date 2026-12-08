// svc.compositor (services.md) over the fake compositor: fields as signals, lists of live items
// that keep their identity by id, the focused items, methods as recorded commands.
import { host } from 'lunebar:/lunebar/host.js';
import { assert_eq, run, settle, test } from './harness.js';

/**
 * @param {string} id
 * @param {Record<string, unknown>} [fields]
 */
const ws = (id, fields = {}) => ({ id, index: Number(id), output: 'DP-1', ...fields });

/** @param {Record<string, unknown>[]} workspaces */
function send(workspaces) {
    host.fake_compositor({
        caps: ['workspaces', 'windows'],
        workspaces,
        windows: [{ id: 'w1', title: 'term', app_id: 'foot', workspace: '1', focused: true }],
    });
}

// Before importing 'lunebar', which reads bar.caps once.
send([ws('1', { active: true, focused: true }), ws('2')]);
const { caps, svc } = await import('lunebar');
const compositor = svc.compositor;

/** @param {() => unknown} fn */
function thrown(fn) {
    try {
        fn();
    } catch (e) {
        return e instanceof Error ? e.message : String(e);
    }
    throw new Error('it did not throw');
}

test('bar.caps is the compositor’s', () => {
    assert_eq([caps.workspaces, caps.windows, caps.overview], [true, true, false]);
});

test('constants are plain, the rest signals', () => {
    assert_eq([compositor.available, compositor.name], [true, 'fake']);
    const [one, two] = compositor.workspaces.get();
    assert_eq([one.id, one.index.get(), one.name.get(), one.active.get()], ['1', 1, null, true]);
    assert_eq(two.active.get(), false);
    assert_eq(compositor.focused_workspace.get(), one);
    assert_eq(compositor.focused_window.get().title.get(), 'term');
    assert_eq(compositor.keyboard_layouts.get(), []);
});

test('a snapshot updates items in place, adds and removes them', async () => {
    const [one, two] = compositor.workspaces.get();
    send([ws('2', { name: 'web', active: true, focused: true }), ws('3'), ws('1')]);
    await settle();
    const list = compositor.workspaces.get();
    assert_eq(
        list.map((/** @type {{ id: string }} */ w) => w.id),
        ['2', '3', '1'],
    );
    assert_eq([list[0] === two, list[2] === one], [true, true]);
    assert_eq([two.name.get(), one.active.get()], ['web', false]);
    // The focused item is the list's own object, even one added in the same snapshot.
    assert_eq(compositor.focused_workspace.get(), two);
    send([ws('4', { focused: true })]);
    await settle();
    assert_eq(compositor.focused_workspace.get(), compositor.workspaces.get()[0]);
    assert_eq(compositor.focused_workspace.get().id, '4');
});

test('methods run commands; one without its capability throws', () => {
    host.compositor_commands();
    compositor.workspaces.get()[0].focus();
    compositor.focus_workspace('9');
    compositor.focused_window.get().close();
    assert_eq(host.compositor_commands(), [
        'FocusWorkspace("4")',
        'FocusWorkspace("9")',
        'CloseWindow("w1")',
    ]);
    assert_eq(
        thrown(() => compositor.toggle_overview()),
        'compositor: toggle_overview needs caps.overview',
    );
});

test('an unknown service throws, with a suggestion', () => {
    assert_eq(
        thrown(() => /** @type {any} */ (svc).compositr),
        "svc.compositr: no such service (did you mean 'compositor'?)",
    );
});

test('the runtime holds one subscription', () => {
    assert_eq(host.handle_counts().subscriptions, 1);
});

await run();
