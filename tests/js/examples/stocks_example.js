// The stocks example (examples/stocks/) over the test server, answering with a recorded Yahoo
// Finance spark reply (fixtures/stocks/, NVDA and AAPL after the close on 10 December 2026). Needs
// a display, so it skips (exit 77) without one; run it in headless Sway.
import { host } from 'lunebar:/lunebar/core/host.js';
import { current_owner, Owner } from 'lunebar:/lunebar/reactive/owner.js';
import { build, Mount } from 'lunebar:/lunebar/widgets/runtime/mount.js';
import { assert_eq, needs_display, run, settle, test, until, wait } from '../harness.js';

needs_display();

const { dropdown, on_cleanup, read } = await import('lunebar');
const { assert_frees, has, output, texts, with_class } = await import('../tree.js');
// A path tsc doesn't follow: the example is checked as a config is (tools/types/jsconfig.json).
const example = '../../../examples/stocks/stocks.js';
/** @type {{ stocks: (options?: object) => any, parse: (reply: unknown) => any[],
 *   trading: (list: any[], now: number) => boolean }} */
const { stocks, parse, trading } = await import(example);

const reply = /** @type {string} */ (await read('../fixtures/stocks/spark.json'));
const api = `${host.http_server()}/spark`;
host.http_route('/spark', { body: reply });

/** The widget in a window of its own, which its dropdown's popover needs; its tree on each call. */
async function on_window() {
    const owner = new Owner(current_owner());
    const widget = build(
        stocks({ symbols: ['NVDA', 'AAPL'], api }),
        new Mount({ output, bar: 'main', owner }),
    );
    const window = host.test_window(widget.id);
    on_cleanup(() => host.free(window));
    for (let i = 0; i < 100 && !widget.geometry(); i++) await wait(20);
    return () => host.inspect(widget.id);
}
const tree = await on_window();
await until(() => texts(tree()).length > 0);

test('a reply is shaped: sorted, names cut, the after-hours price, the closes', () => {
    const [aapl, nvda] = parse(JSON.parse(reply));
    assert_eq([aapl.symbol, aapl.name, nvda.name], ['AAPL', 'Apple', 'NVIDIA']);
    assert_eq([aapl.price, aapl.after_hours, aapl.change < 0], [338.65, 339.1, true]);
    assert_eq([nvda.previous_close, nvda.closes.length], [125.57, 27]);
    assert_eq([nvda.opens_at, nvda.closes_at], [1796999400_000, 1797022800_000]);
});

test('the market is open within any stock’s session', () => {
    const list = parse(JSON.parse(reply));
    assert_eq(trading(list, 1796999400_000), true, 'at the open');
    assert_eq(trading(list, 1797022800_000), false, 'at the close');
    assert_eq(trading([], 1797000000_000), false, 'with no stocks');
});

test('the request names the symbols', () => {
    const [hit] = host.http_hits().filter((h) => h.path === '/spark');
    assert_eq(hit.query.includes('symbols=NVDA%2CAAPL'), true, hit.query);
});

test('the bar shows one quote, tinted by its change', () => {
    const shown = texts(tree()).slice(0, 3);
    const aapl = shown[0] === 'AAPL';
    assert_eq(shown, aapl ? ['AAPL', '338.65', '−0.81%'] : ['NVDA', '127.53', '+1.56%']);
    const [root] = with_class(tree(), 'stocks');
    assert_eq(has(root, aapl ? 'down' : 'up'), true, root.classes.join(' '));
    // The row's tone says the change's meaning; the graph and change text follow it.
    assert_eq(has(root, aapl ? 'tone-danger' : 'tone-success'), true, root.classes.join(' '));
    // A structured tooltip: the stock's name, what the bar does, and its hints.
    assert_eq(
        root.tooltip,
        `${aapl ? 'Apple' : 'NVIDIA'} · the next stock each minute\n` +
            'Click to see the watchlist · scroll to move through them',
    );
});

test('the dropdown: a row per stock, its range and after-hours, toned by its change', async () => {
    dropdown.open('stocks');
    await settle();
    const pill = with_class(tree(), 'chip')[0];
    assert_eq([texts(pill), has(pill, 'tone-neutral')], [['Closed'], true]);
    assert_eq(has(with_class(tree(), 'watchlist')[0], 'width-md'), true, 'a panel width tier');
    const rows = () => with_class(tree(), 'stock');
    assert_eq(rows()[0].tooltip, 'Click to open it on Yahoo Finance');
    assert_eq(
        rows().map((r) => texts(r)),
        [
            ['AAPL', 'Apple', '338.17 – 342.35', '338.65', '−0.81%', 'AH 339.10  +0.13%'],
            ['NVDA', 'NVIDIA', '123.88 – 128.92', '127.53', '+1.56%', 'AH 127.99  +0.36%'],
        ],
    );
    // A row's change tones its graph and pill: AAPL is down, NVDA up.
    assert_eq([has(rows()[0], 'down'), has(rows()[1], 'up')], [true, true]);
    assert_eq(has(with_class(rows()[0], 'chip')[0], 'tone-danger'), true);
    assert_eq(has(with_class(rows()[1], 'chip')[0], 'tone-success'), true);
    // Each row is a sunken card, raised by the control's hover.
    assert_eq(
        rows().map((r) => has(r, 'surface-sunken')),
        [true, true],
        rows()[0].classes.join(' '),
    );
    dropdown.close();
});

test('the widget frees', async () => {
    await assert_frees(() => stocks({ name: 'another', api }));
});

await run();
