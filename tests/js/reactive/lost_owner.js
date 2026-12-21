// Once the config has loaded, config code that makes something with no owner (after an `await`)
// is warned at its line. A module of its own: marking the config loaded can't be undone.
import { host } from 'lunebar:/lunebar/core/host.js';
import { location } from 'lunebar:/lunebar/core/report.js';
import { config_loaded, current_owner, Owner, root } from 'lunebar:/lunebar/reactive/owner.js';
import * as bar from 'lunebar';
import { assert_eq, run, test } from '../harness.js';

const HERE = location(new Error()).file ?? '';

/**
 * The warnings logged while `fn` runs, as `[file, line, message]`.
 *
 * @param {() => Promise<unknown>} fn
 */
async function warnings(fn) {
    /** @type {[string, number, string][]} */
    const seen = [];
    const log = host.log;
    host.log = (level, source, target, file, line, message) => {
        if (level === 'warn') seen.push([file ?? '', line, message]);
        else log(level, source, target, file, line, message);
    };
    try {
        await fn();
    } finally {
        host.log = log;
    }
    return seen;
}

config_loaded();

test('a timer made after an await is warned once, at its line', async () => {
    const owner = new Owner(current_owner());
    const seen = await warnings(() => {
        owner.run(() =>
            bar.effect(async () => {
                await bar.sleep(0.01);
                for (let i = 0; i < 2; i++) bar.every(1, () => {});
            }),
        );
        // Not bar.sleep: this test is `async` too, and would lose its owner as well.
        return new Promise((resolve) => setTimeout(resolve, 50));
    });
    owner.dispose();
    assert_eq(seen.length, 1, JSON.stringify(seen));
    const [file, , message] = seen[0];
    assert_eq(HERE.endsWith(file), true, file);
    assert_eq(message.startsWith('made outside any owner (after an await?)'), true, message);
});

test('code run under an owner, the root included, is not warned', async () => {
    const seen = await warnings(async () => {
        bar.every(1, () => {})();
        root.run(() => bar.after(1, () => {}))();
        bar.effect(function* () {
            yield bar.sleep(0.01);
            bar.every(1, () => {})();
        });
        await bar.sleep(0.05);
    });
    assert_eq(seen, []);
});

await run();
