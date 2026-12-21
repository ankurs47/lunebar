// checks.js: the value checks props and config share, their combinators, and `expect`'s message.
import {
    expect,
    list_of,
    name,
    number,
    positive,
    positive_duration,
    record_of,
} from 'lunebar:/lunebar/validate/checks.js';
import { assert_eq, run, test, thrown } from '../harness.js';

test('list_of passes a list whose every item passes', () => {
    const check = list_of(number, 'a list of numbers');
    assert_eq(check([1, 2]), null);
    assert_eq(check([]), null);
    assert_eq(check([1, 'x']), 'a list of numbers');
    assert_eq(check({ 0: 1 }), 'a list of numbers');
});

test('record_of checks a plain object’s values, and its keys when asked', () => {
    const check = record_of(number, 'thresholds', name);
    assert_eq(check({ warning: 70 }), null);
    assert_eq(check({ warning: '70' }), 'thresholds');
    assert_eq(check({ 'no good': 70 }), 'thresholds');
    assert_eq(check([70]), 'thresholds');
});

test('positive and positive_duration reject zero, negatives and non-finite values', () => {
    assert_eq(positive(5), null);
    for (const v of [0, -1, Infinity, NaN, '5'])
        assert_eq(positive(v), 'a number above 0', String(v));
    assert_eq(positive_duration('10m'), null);
    assert_eq(positive_duration(0.5), null);
    for (const v of [0, -1, Infinity, '0s', 'soon', null])
        assert_eq(typeof positive_duration(v), 'string', String(v));
});

test('expect returns the value or throws at its path', () => {
    assert_eq(expect(number, 3, 'a.b'), 3);
    assert_eq(
        thrown(() => expect(number, '3', 'a.b')).message,
        'a.b: expected a number, got the string "3"',
    );
});

await run();
