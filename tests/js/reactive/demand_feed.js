// DemandFeed (demand_feed.js): what a built-in's feed and a custom service's share.
import { DemandFeed } from 'lunebar:/lunebar/reactive/demand_feed.js';
import { Readers } from 'lunebar:/lunebar/reactive/source.js';
import { effect } from 'lunebar';
import { assert_eq, run, settle, test, wait } from '../harness.js';

/** @param {() => Promise<unknown> | void} run_feed */
const feed_of = (run_feed) =>
    new DemandFeed(
        new Readers(
            () => {},
            () => {},
        ),
        run_feed,
    );

test('touches before the microtask are one run', async () => {
    let runs = 0;
    const feed = feed_of(() => void runs++);
    feed.touch();
    feed.touch();
    assert_eq(runs, 0, 'asked after the reader that read');
    await settle();
    assert_eq(runs, 1);
    feed.touch();
    await settle();
    assert_eq(runs, 2, 'a later touch runs again');
});

test('touches while a run is pending are held back until it settles', async () => {
    let runs = 0;
    /** @type {() => void} */
    let finish = () => {};
    const feed = feed_of(() => {
        runs++;
        return new Promise((resolve) => (finish = () => resolve(undefined)));
    });
    feed.touch();
    await settle();
    feed.touch();
    await wait(10);
    feed.touch();
    await settle();
    assert_eq(runs, 1, 'one run in flight');
    finish();
    await settle();
    feed.touch();
    await settle();
    assert_eq(runs, 2);
});

test('a rejected run is let go too', async () => {
    let runs = 0;
    const feed = feed_of(() => {
        runs++;
        return Promise.reject(new Error('never ready'));
    });
    feed.touch();
    await settle();
    feed.touch();
    await settle();
    assert_eq(runs, 2);
});

test('a read in a computation counts as a reader; outside one it touches', async () => {
    let runs = 0;
    let firsts = 0;
    const feed = new DemandFeed(
        new Readers(
            () => void firsts++,
            () => {},
        ),
        () => void runs++,
    );
    effect(() => feed.read());
    await settle();
    assert_eq([firsts, runs], [1, 0], 'counted, not run');
    feed.read();
    await settle();
    assert_eq(runs, 1);
});

await run();
