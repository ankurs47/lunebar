// Blueprints, ranges and other widget logic that needs no display (widgets.md, api.md "Widget
// syntax"). Building into GTK widgets is tested in widgets.js.

import { location } from 'lunebar:/lunebar/core/report.js';
import { current_owner, Owner } from 'lunebar:/lunebar/reactive/owner.js';
import { run_command, scroll_steps } from 'lunebar:/lunebar/widgets/runtime/common.js';
import { DROPDOWN, dropdown_of } from 'lunebar:/lunebar/widgets/runtime/mount.js';
import { Range } from 'lunebar:/lunebar/widgets/runtime/range.js';
import { icon, state, w } from 'lunebar';
import { assert_eq, run, test, thrown } from '../harness.js';

test('content first, then options', () => {
    const a = w.row(['x', w.label('y')], { gap: 'sm' });
    assert_eq([a.props.gap, a.children.length], ['sm', 2]);
    assert_eq(w.row('x').children, ['x'], 'a single child');
    assert_eq(w.row().children, []);
    const s = state('t');
    assert_eq(w.label(s).props.text === s, true, 'a signal as the content');
    assert_eq(w.label('hi', { class: 'a' }).props, { class: 'a', text: 'hi' });
    const row = () => 'x';
    const each = w.each(state([]), row, { key: 'name' });
    assert_eq([each.props.row === row, each.props.key], [true, 'name']);
    assert_eq(w.show(true, 'on').props, { when: true, child: 'on' });
});

test('wrong argument shapes throw with the usage', () => {
    // The types catch these too; each `@ts-expect-error` below is a mistake made on purpose.
    assert_eq(
        // @ts-expect-error
        thrown(() => w.label('a', 'b')).message,
        'w.label(text, options): expected an object of options last, got a string',
    );
    assert_eq(
        // @ts-expect-error
        thrown(() => w.label('a', {}, {})).message,
        'w.label(text, options): too many arguments',
    );
    assert_eq(
        // @ts-expect-error
        thrown(() => w.label('a', { text: 'b' })).message,
        "w.label(text, options): 'text' goes first, not in the options",
    );
});

test('children are flattened, and null, undefined and booleans dropped', () => {
    const bp = w.column([null, ['a', [false, 'b']], undefined, true, 3]);
    assert_eq(bp.children, ['a', 'b', 3]);
});

test('a misspelt option throws at the caller, with a suggestion', () => {
    // @ts-expect-error: misspelt on purpose
    const e = thrown(() => w.label('x', { max_char: 3 }));
    assert_eq(e.message, "w.label: 'max_char' is not an option (did you mean 'max_chars'?)");
    const { file } = location(e);
    assert_eq(file?.endsWith('/tests/js/widgets/blueprints.js'), true, `file ${file}`);
});

test('gap is a step of the space scale; numeric spacing is no option', () => {
    assert_eq(w.grid([], { gap: 'none' }).props.gap, 'none');
    // @ts-expect-error: not a step, on purpose
    const e = thrown(() => w.column([], { gap: 'huge' }));
    assert_eq(
        e.message,
        `w.column: 'gap': expected one of 'none', 'xs', 'sm', 'md', 'lg', got the string "huge"`,
    );
    // @ts-expect-error: removed on purpose
    const spacing = thrown(() => w.group([], { spacing: 4 }));
    assert_eq(spacing.message.startsWith("w.group: 'spacing' is not an option"), true);
});

test('an inherited name is not an option', () => {
    const e = thrown(() => w.label('x', /** @type {any} */ ({ toString: 'x' })));
    assert_eq(e.message, "w.label: 'toString' is not an option");
});

test('a static value of the wrong type throws; a signal is checked when built', () => {
    // @ts-expect-error: the wrong type on purpose, here and below
    const e = thrown(() => w.row([], { homogeneous: 'yes' }));
    assert_eq(e.message, `w.row: 'homogeneous': expected true or false, got the string "yes"`);
    // @ts-expect-error
    w.row([], { homogeneous: state('yes') });
    // @ts-expect-error
    const align = thrown(() => w.label('x', { halign: 'left' }));
    assert_eq(
        align.message,
        "w.label: 'halign': expected one of 'start', 'center', 'end', 'fill', got the string \"left\"",
    );
});

test('a bad child throws', () => {
    assert_eq(
        // @ts-expect-error: not a child, on purpose
        thrown(() => w.row([1, [new Map()]])).message,
        'w.row: children[1]: expected a widget, text, a signal or a function, got an object',
    );
});

test('a click handler is a function or a command', () => {
    w.button('x', { on_click: ['foot'], on_right_click: () => {} });
    assert_eq(
        thrown(() => w.button('x', { on_click: /** @type {any} */ ([]) })).message,
        "w.button: 'on_click': expected a function, or a command like ['foot'], got an array",
    );
});

test('a button needs a primary click action: on_click or a dropdown the left button opens', () => {
    const wrong =
        'w.button: give on_click, or a dropdown the left button opens; a middle or right click alone goes on a w.row or w.column';
    assert_eq(thrown(() => w.button('x')).message, wrong);
    assert_eq(thrown(() => w.button('x', { on_middle_click: () => {} })).message, wrong);
    assert_eq(
        thrown(() => w.button('x', { dropdown: w.dropdown(() => 'y', { button: 'right' }) }))
            .message,
        wrong,
    );
    w.button('x', { on_click: () => {} });
    w.button('x', { dropdown: () => 'y' });
    w.row(['x'], { on_middle_click: () => {} });
});

test('an icon button needs an icon and a primary click action', () => {
    assert_eq(
        thrown(() => w.icon_button(icon.close)).message.startsWith('w.icon_button: give on_click'),
        true,
    );
    assert_eq(
        thrown(() => w.icon_button(/** @type {any} */ (undefined), { on_click: () => {} })).message,
        "w.icon_button(icon, options): 'icon' is missing",
    );
    w.icon_button(icon.close, { tooltip: 'Close', on_click: () => {} });
});

test('confirm: true, a prompt or { prompt, timeout }, and only with on_click', () => {
    const on_click = () => {};
    /** @type {import('lunebar:/lunebar/widgets/runtime/confirm.js').Confirm[]} */
    const given = [true, 'Sure?', { prompt: 'Sure?', timeout: '2s' }, { timeout: 1 }];
    for (const confirm of given) {
        w.button('x', { confirm, on_click });
    }
    for (const confirm of [{ wait: 1 }, { prompt: 42 }, { prompt: null }, false]) {
        assert_eq(
            thrown(() =>
                w.button('x', { confirm: /** @type {any} */ (confirm), on_click }),
            ).message.startsWith(
                "w.button: 'confirm': expected true, a prompt, or { prompt, timeout }",
            ),
            true,
            JSON.stringify(confirm),
        );
    }
    const wrong = "'confirm' needs on_click, and no dropdown on the left button";
    assert_eq(
        thrown(() => w.icon_button(icon.close, { confirm: true, dropdown: () => 'y' })).message,
        `w.icon_button: ${wrong}`,
    );
    assert_eq(
        thrown(() => w.button('x', { confirm: true, on_click, dropdown: () => 'y' })).message,
        `w.button: ${wrong}`,
        'the dropdown would replace on_click',
    );
    const right = w.dropdown(() => 'y', { button: 'right' });
    w.button('x', { confirm: true, on_click, dropdown: right });
});

test('a command handler spawns it, then closes the dropdown it is in', () => {
    let closed = 0;
    const owner = new Owner(current_owner());
    const dropdown = { close: () => closed++, anchor_owner: owner, max_height: null };
    owner.provide(DROPDOWN, dropdown);
    run_command(['true'], dropdown_of(owner));
    run_command(['true'], dropdown_of(new Owner(owner)));
    run_command(['true'], dropdown_of(new Owner(current_owner())));
    assert_eq(closed, 2);
    owner.dispose();
});

test('a command part that throws is reported, and the dropdown still closes', () => {
    let closed = 0;
    const owner = new Owner(current_owner());
    const dropdown = { close: () => closed++, anchor_owner: owner, max_height: null };
    const boom = () => {
        throw new Error('no part');
    };
    run_command(['true', boom], dropdown);
    assert_eq(closed, 1);
    owner.dispose();
});

test('an icon reference is a child', () => {
    assert_eq(w.row([icon.cpu]).children[0], icon.cpu);
});

test('handlers and names are not reactive: a function is the value', () => {
    const fn = () => {};
    assert_eq(w.label('x', { on_click: fn }).props.on_click === fn, true);
    assert_eq(
        thrown(() => w.label('x', { name: 'has space' })).message.startsWith("w.label: 'name'"),
        true,
    );
});

test('an undefined prop counts as not given', () => {
    const bp = w.label('x', { visible: undefined });
    assert_eq('visible' in bp.props, false);
});

test('blueprints are frozen', () => {
    const bp = w.label('x');
    assert_eq(
        Object.isFrozen(bp) && Object.isFrozen(bp.props) && Object.isFrozen(bp.children),
        true,
    );
});

/** A host that records its children in order, standing in for a GtkBox. */
function fake_host() {
    /** @type {string[]} */
    const children = [];
    return {
        children,
        place: (/** @type {string} */ widget, /** @type {string | null} */ after) => {
            const i = children.indexOf(widget);
            if (i >= 0) children.splice(i, 1);
            children.splice(after === null ? 0 : children.indexOf(after) + 1, 0, widget);
        },
        remove: (/** @type {string} */ widget) => children.splice(children.indexOf(widget), 1),
    };
}

test('a range keeps its place among its siblings', () => {
    const host = fake_host();
    const top = new Range(host);
    top.append('a');
    const nested = new Range(host);
    top.append(nested);
    top.append('z');
    nested.append('m');
    nested.append('n');
    assert_eq(host.children, ['a', 'm', 'n', 'z']);
    nested.set_parts(['n', 'x', 'm']);
    assert_eq(host.children, ['a', 'n', 'x', 'm', 'z']);
    nested.clear();
    assert_eq(host.children, ['a', 'z']);
});

test('an empty range first in its parent places after the parent range’s predecessor', () => {
    const host = fake_host();
    const top = new Range(host);
    top.append('a');
    const outer = new Range(host);
    top.append(outer);
    const inner = new Range(host);
    outer.append(inner);
    outer.append('o');
    inner.append('i');
    assert_eq(host.children, ['a', 'i', 'o']);
    outer.set_parts(['o', inner]);
    assert_eq(host.children, ['a', 'o', 'i']);
});

test('scroll steps: one per discrete step, vertical first', () => {
    assert_eq(scroll_steps(0, -1), ['up']);
    assert_eq(scroll_steps(0, 2), ['down', 'down']);
    assert_eq(scroll_steps(1, 0), ['right']);
    assert_eq(scroll_steps(0, 0), []);
});

await run();
