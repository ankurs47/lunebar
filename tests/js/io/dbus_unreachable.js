// bar.dbus on buses that can't be reached (#253): tests/js.rs runs this with both bus addresses
// pointing nowhere.
import { host } from 'lunebar:/lunebar/core/host.js';
import { Owner } from 'lunebar:/lunebar/reactive/owner.js';
import { dbus } from 'lunebar';
import { assert_eq, live, run, test, until, wait } from '../harness.js';

test('watch_name on a bus that cannot be reached has no owner, without a config error', async () => {
    /** @type {string[]} */
    const errors = [];
    const log = host.log;
    host.log = (level, source, target, file, line, message) => {
        if (source === 'config') errors.push(message);
        log(level, source, target, file, line, message);
    };
    const before = live('dbus');
    const owner = new Owner();
    try {
        const owned = owner.run(() => dbus.session.watch_name('org.freedesktop.Notifications'));
        await until(() => live('dbus') === before + 1);
        await wait(50);
        assert_eq(owned.peek(), false);
        assert_eq(errors, [], 'config errors');
    } finally {
        host.log = log;
        owner.dispose();
    }
    assert_eq(live('dbus'), before, 'freed');
});

await run();
