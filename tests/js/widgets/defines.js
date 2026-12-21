// `w.define` and `bar.check` at the call (widgets.md, "Defining widgets"): what needs no display.
// Building defined widgets and the parts is parts.js.

import { location } from 'lunebar:/lunebar/core/report.js';
import { check, state, w } from 'lunebar';
import { assert_eq, run, test, thrown } from '../harness.js';

const fact = w.define('my_fact', {
    content: [check.string, check.any],
    options: { unit: check.optional(check.string), on_pick: check.callback },
    fixed: ['on_pick'],
    render: ([caption, value]) => w.row([caption, value]),
});

test('content and options are checked at the caller, with a suggestion', () => {
    // The types catch these too; each `@ts-expect-error` below is a mistake made on purpose.
    // @ts-expect-error
    const misspelt = thrown(() => fact('CPU', 1, { units: '%' }));
    assert_eq(misspelt.message, "w.my_fact: 'units' is not an option (did you mean 'unit'?)");
    assert_eq(location(misspelt).file?.endsWith('/tests/js/widgets/defines.js'), true);
    // @ts-expect-error
    assert_eq(thrown(() => fact(3, 1)).message, 'w.my_fact: argument 1: expected a string, got 3');
    // @ts-expect-error
    assert_eq(thrown(() => fact('a', 1, {}, {})).message, 'w.my_fact: too many arguments');
    assert_eq(
        // @ts-expect-error
        thrown(() => fact('a', 1, { on_pick: 'x' })).message,
        'w.my_fact: \'on_pick\': expected a function, got the string "x"',
    );
});

test('reactive content and options pass at the call; common props are taken', () => {
    const bp = fact(() => 'CPU', state(1), { unit: state('%'), class: 'big', tooltip: 't' });
    assert_eq(bp.props.class, 'big');
    assert_eq(
        thrown(() => fact('a', 1, { tooltip: 'a', tooltip_markup: 'b' })).message,
        "w.my_fact: 'tooltip' is plain text, 'tooltip_markup' markup: give one",
    );
});

test('setup runs once per call, after the checks, with the content and own options', () => {
    /** @type {unknown[][]} */
    const calls = [];
    const shared = w.define('shared', {
        content: [check.string],
        options: { every: check.number },
        setup: (content, options) => calls.push([content, options]),
        render: () => '',
    });
    shared('a', { every: 5, class: 'x' });
    // @ts-expect-error: the wrong type on purpose
    thrown(() => shared('b', { every: 'often' }));
    assert_eq(calls, [[['a'], { every: 5 }]]);
});

test('a bad spec throws at w.define', () => {
    assert_eq(
        thrown(() => w.define('a b', { options: {}, render: () => '' })).message,
        'w.define: the type: expected a name of letters, digits, _ and -, got the string "a b"',
    );
    assert_eq(
        thrown(() =>
            w.define('x', { options: { a: /** @type {any} wrong */ (1) }, render: () => '' }),
        ).message,
        "w.define: 'options': expected an object of checks by option, got an object",
    );
    assert_eq(
        thrown(() => w.define('x', { options: {}, fixed: ['b'], render: () => '' })).message,
        'w.define: \'fixed\': the string "b" is no option or content',
    );
    assert_eq(
        thrown(() => w.define('x', /** @type {any} misspelt */ ({ options: {}, rendr: () => '' })))
            .message,
        "w.define: 'rendr' is not an option (did you mean 'render'?)",
    );
});

test('bar.check: the vocabulary, and lists, records and optional values', () => {
    assert_eq([check.number(1), check.number('1')], [null, 'a number']);
    assert_eq(check.one_of('a', 'b')('c'), "one of 'a', 'b'");
    assert_eq(check.signal(state(1)), null);
    assert_eq(check.icon('cpu-symbolic'), null);
    assert_eq(check.command(['foot']), null);
    const numbers = check.list_of(check.number);
    assert_eq([numbers([1, 2]), numbers('x')], [null, 'a list']);
    assert_eq(numbers([1, 'x']), 'a list whose item 1 is a number, not the string "x"');
    const by_name = check.record_of(check.string);
    assert_eq(by_name({ a: 2 }), "an object whose 'a' is a string, not 2");
    const maybe = check.optional(check.number);
    assert_eq([maybe(null), maybe(undefined), maybe('x')], [null, null, 'a number, or null']);
});

await run();
