// checks.js: the value checks props and config share, their combinators, and `expect`'s message.
import { expect, list_of, name, number, record_of } from 'lunebar:/lunebar/checks.js';
import { assert_eq, run, test } from './harness.js';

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

test('expect returns the value or throws at its path', () => {
    assert_eq(expect(number, 3, 'a.b'), 3);
    let message = '';
    try {
        expect(number, '3', 'a.b');
    } catch (e) {
        message = /** @type {Error} */ (e).message;
    }
    assert_eq(message, 'a.b: expected a number, got the string "3"');
});

await run();
