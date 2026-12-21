// bar.arming (api.md, "Arming"): a first press arms its key, a second within the timeout runs it,
// another key takes over, and the timeout or the owner going disarms it.
import { current_owner, Owner } from 'lunebar:/lunebar/reactive/owner.js';
import { arming } from 'lunebar';
import { assert_eq, run, test, thrown, wait } from '../harness.js';

test('a second press of the armed key runs it and disarms', () => {
    const a = arming();
    let runs = 0;
    const go = () => ++runs;
    a.press('reboot', go);
    assert_eq([a.armed.peek(), runs], ['reboot', 0]);
    assert_eq(a.press('reboot', go), 1, "the run's result");
    assert_eq([a.armed.peek(), runs], [null, 1]);
    a.disarm();
});

test('another key takes over; disarm forgets it', () => {
    const a = arming();
    let runs = 0;
    a.press('reboot', () => ++runs);
    a.press('power_off', () => ++runs);
    assert_eq([a.armed.peek(), runs], ['power_off', 0]);
    a.press('reboot', () => ++runs);
    assert_eq([a.armed.peek(), runs], ['reboot', 0], 'a press of the other key arms it again');
    a.disarm();
    a.press('reboot', () => ++runs);
    assert_eq([a.armed.peek(), runs], ['reboot', 0]);
    a.disarm();
});

test('the timeout disarms', async () => {
    const a = arming({ timeout: '60ms' });
    a.press('logout', () => {});
    await wait(20);
    assert_eq(a.armed.peek(), 'logout');
    await wait(80);
    assert_eq(a.armed.peek(), null);
});

test('the owner going stops its timers, so it stays as it was', async () => {
    const owner = new Owner(current_owner());
    const a = /** @type {ReturnType<typeof arming>} */ (
        owner.run(() => arming({ timeout: '40ms' }))
    );
    a.press('logout', () => {});
    owner.dispose();
    await wait(80);
    assert_eq(a.armed.peek(), 'logout', 'no timer fired after disposal');
});

test('options and arguments are checked', () => {
    assert_eq(thrown(() => arming({ timeout: 'soon' })).message.includes('timeout'), true);
    const a = arming();
    const { message } = thrown(() => a.press('x', /** @type {any} */ (null)));
    assert_eq(message.includes('what to run'), true, message);
});

test('a timeout of 0 or less is refused', () => {
    for (const timeout of [0, -1, '0s']) {
        assert_eq(
            thrown(() => arming({ timeout })).message.startsWith('bar.arming'),
            true,
            `${timeout}`,
        );
    }
});

await run();
