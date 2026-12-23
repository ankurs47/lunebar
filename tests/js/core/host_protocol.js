// Host protocol conformance checks (docs/design/host.md): value crossing rules, cyclic/deep
// value rejection, whole-number checks, idempotent handle freeing, and module resolution.
import { host } from 'lunebar:/lunebar/core/host.js';
import { assert_eq, rejection, run, test, thrown } from '../harness.js';

test('__host is removed from globalThis once host.js loads', () => {
    assert_eq('__host' in globalThis, false);
});

test('cyclic values and values nested past 64 deep throw TypeError', () => {
    /** @type {Record<string, unknown>} */
    const cycle = {};
    cycle.self = cycle;
    const cyclic = thrown(() => host.service_configure(null, cycle));
    assert_eq(cyclic instanceof TypeError, true);
    assert_eq(cyclic.message.includes('nested more than 64 deep'), true);

    /** @type {Record<string, unknown>} */
    let deep = {};
    for (let i = 0; i < 70; i++) deep = { next: deep };
    const nested = thrown(() => host.service_configure(null, deep));
    assert_eq(nested instanceof TypeError, true);
    assert_eq(nested.message.includes('nested more than 64 deep'), true);
});

test('functions, symbols and BigInts cannot cross to the host', () => {
    const fn = thrown(() => host.service_configure(null, { f: () => {} }));
    assert_eq(fn instanceof TypeError, true);
    assert_eq(fn.message.includes("function can't cross"), true);

    const sym = thrown(() => host.service_configure(null, { s: Symbol('x') }));
    assert_eq(sym instanceof TypeError, true);

    const big = thrown(() => host.service_configure(null, { n: 1n }));
    assert_eq(big instanceof TypeError, true);
});

test('whole-number arguments accept integral floats and reject fractions or out-of-range', () => {
    assert_eq(host.format_time('%Y', 1_767_350_527_500_000.0, 'UTC'), '2026');
    for (const bad of [3.5, 1e20, Number.NaN, Number.POSITIVE_INFINITY]) {
        const e = thrown(() => host.format_time('%Y', bad, 'UTC'));
        assert_eq(e instanceof TypeError, true);
        assert_eq(e.message.includes('expected a whole number'), true);
    }
});

test('freeing handles is idempotent and handle_counts returns to baseline', () => {
    const before = host.handle_counts().tokens ?? 0;
    const tok = host.token();
    assert_eq(tok > 0, true);
    assert_eq(host.handle_counts().tokens, before + 1);
    host.free(tok);
    host.free(tok);
    host.free(0);
    assert_eq(host.handle_counts().tokens ?? 0, before);
});

test('module resolution rejects unknown bare names, missing built-ins and bad file URIs', async () => {
    const load = (/** @type {string} */ spec) => import(spec);
    const bare = await rejection(load('lodash'));
    assert_eq(bare.message.includes("can't resolve 'lodash'"), true);

    const missing = await rejection(load('lunebar:/no_such_module.js'));
    assert_eq(missing.message.includes('no built-in module'), true);

    const bad_uri = await rejection(load('file:///tmp/100%/bad.js'));
    assert_eq(bad_uri.message.includes("can't import"), true);
});

test('relative and normalized module imports resolve config files', async () => {
    const dir = host.temp_dir();
    host.write_file(`${dir}/lib.js`, 'export const answer = 42;\n');
    host.write_file(`${dir}/entry.js`, "export { answer } from './sub/../lib.js';\n");
    const mod = await import(`${dir}/./entry.js`);
    assert_eq(mod.answer, 42);
});

test('generic fake service hooks reject unknown service names', () => {
    assert_eq(thrown(() => host.fake_service('nope', {})) instanceof TypeError, true);
    assert_eq(thrown(() => host.service_requests('nope')) instanceof TypeError, true);
    assert_eq(thrown(() => host.service_following('nope')) instanceof TypeError, true);
    assert_eq(
        thrown(() => host.fake_service('battery', {}, { on_follow: true })) instanceof TypeError,
        true,
    );
});

await run();
