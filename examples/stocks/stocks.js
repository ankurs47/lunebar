// A stock watchlist from Yahoo Finance. The bar shows one stock at a time, the next each minute
// (scroll to move through them); its dropdown has a row per stock, and a row's click opens its
// day: chart, range, previous close, after-hours price and a button to its Yahoo Finance page.
//
// Copy this folder into ~/.config/lunebar, then in init.js:
//   import { stocks } from './stocks/stocks.js';
//   center: [stocks({ symbols: ['AAPL', 'NVDA'] })],
// and in style.css: @import url("stocks/stocks.css");

import { check, derive, dropdown, format, http, icon, poll, spawn, state, w } from 'lunebar';

const SYMBOLS = ['AAPL', 'AMZN', 'GOOGL', 'META', 'MSFT', 'NVDA', 'TSLA'];
const SPARK = 'https://query1.finance.yahoo.com/v7/finance/spark';
const CHART = icon.glyph(0xf0128, 'utilities-system-monitor-symbolic');
const YAHOO = icon.glyph(0xf19e, 'web-browser-symbolic'); // Font Awesome's Yahoo logo

const money = (x) => x.toFixed(2);
const percent = (x) => `${x >= 0 ? '+' : '−'}${Math.abs(x).toFixed(2)}%`;
const trend = (change) => (change >= 0 ? 'up' : 'down');

export function parse(reply) {
    const quotes = reply.spark.result.map(({ symbol, response: [{ meta: m, indicators }] }) => {
        const after = m.fulldayPrice ?? null;
        return {
            symbol,
            // "NVIDIA Corporation" is "NVIDIA", "Tesla, Inc." is "Tesla".
            name: (m.shortName || symbol)
                .trim()
                .replace(/,? (Inc\.?|N\.V\.|Corporation|Corp\.?|PBC)( Class [A-Z].*)?$/, ''),
            price: m.regularMarketPrice,
            previous_close: m.chartPreviousClose ?? m.previousClose,
            change: m.regularMarketChangePercent ?? 0,
            // Left out while it would round to a 0.00% move.
            after_hours:
                after !== null && Math.abs(after / m.regularMarketPrice - 1) >= 0.00005
                    ? after
                    : null,
            low: m.regularMarketDayLow,
            high: m.regularMarketDayHigh,
            closes: (indicators.quote[0]?.close ?? []).filter((c) => c !== null),
            opens_at: (m.currentTradingPeriod?.regular?.start ?? 0) * 1000,
            closes_at: (m.currentTradingPeriod?.regular?.end ?? 0) * 1000,
        };
    });
    if (!quotes.length) throw new Error('Yahoo Finance knows none of the symbols');
    return quotes.sort((a, b) => a.symbol.localeCompare(b.symbol));
}

export const trading = (quotes, now) => quotes.some((q) => now >= q.opens_at && now < q.closes_at);

export const stocks = w.define('stocks', {
    options: { symbols: check.list_of(check.string), api: check.string },
    fixed: ['symbols', 'api'],
    setup: (_, { symbols = SYMBOLS, api = SPARK }) => ({
        quotes: poll('5m', () =>
            http
                .json(api, { query: { symbols: symbols.join(','), range: '1d', interval: '15m' } })
                .then(parse),
        ),
        clock: poll(60, () => Date.now(), { align: true, init: Date.now() }),
    }),
    // Until the first reply, every binding below waits: labels stay hidden, lists empty.
    render(_, _options, _context, { quotes, clock }) {
        const shift = state(0);
        const quote = derive(() => {
            const all = quotes.get();
            const i = Math.floor(clock.get() / 60_000) + shift.get();
            return all[((i % all.length) + all.length) % all.length];
        });
        return w.row(
            [
                w.label(
                    quote.map((q) => q.symbol),
                    { class: 'symbol' },
                ),
                w.label(
                    quote.map((q) => money(q.price)),
                    { class: 'price' },
                ),
                w.graph(
                    quote.map((q) => q.closes),
                    {
                        reference: quote.map((q) => q.previous_close),
                        smooth: true,
                        valign: 'center',
                    },
                ),
                w.label(
                    quote.map((q) => percent(q.change)),
                    { class: 'change' },
                ),
            ],
            {
                class: quote.map((q) => trend(q.change)),
                status: quotes,
                tooltip: 'The next stock each minute; scroll to move through them',
                on_scroll: (dir) => shift.set(shift.peek() + (dir === 'up' ? -1 : 1)),
                dropdown: w.dropdown(() => watchlist(quotes, clock)),
            },
        );
    },
});

function watchlist(quotes, clock) {
    const opened = state(null);
    return w.column(
        [
            w.header('Watchlist', {
                icon: CHART,
                subtitle: quotes.updated.map((t) => `Yahoo Finance · ${format.time(t, '%H:%M')}`),
                pill: () => (trading(quotes.get(), clock.get()) ? 'Open' : 'Closed'),
            }),
            w.column([w.each(quotes, (s) => stock(s, opened), { key: 'symbol' })], {
                class: 'quotes',
            }),
        ],
        { class: 'watchlist', status: quotes },
    );
}

// `s` is a quote as w.each gives it: a signal per field.
function stock(s, opened) {
    const open = () => opened.get() === s.symbol.get();
    const summary = w.row([
        w.column(
            [
                w.label(s.symbol, { class: 'symbol', xalign: 0 }),
                w.label(s.name, { class: 'name', xalign: 0, max_chars: 18 }),
            ],
            { hexpand: true },
        ),
        w.graph(s.closes, { reference: s.previous_close, smooth: true, valign: 'center' }),
        w.column([
            w.label(s.price.map(money), { class: 'price', xalign: 1 }),
            w.label(s.change.map(percent), { class: 'change', halign: 'end' }),
        ]),
    ]);
    return w.column(
        [
            w.button(summary, {
                class: 'summary',
                on_click: () => opened.set(open() ? null : s.symbol.peek()),
            }),
            w.revealer(open, day(s), { transition: 'slide_down' }),
        ],
        { class: ['stock', s.change.map(trend), { open }] },
    );
}

function day(s) {
    const after = derive(() => {
        const [a, price] = [s.after_hours.get(), s.price.get()];
        return a === null ? '' : `${money(a)}  ${percent((a / price - 1) * 100)}`;
    });
    const open_page = () => {
        dropdown.close();
        spawn([
            'xdg-open',
            `https://finance.yahoo.com/quote/${encodeURIComponent(s.symbol.peek())}`,
        ]);
    };
    return w.column(
        [
            w.graph(s.closes, { kind: 'area', reference: s.previous_close, smooth: true }),
            w.row(
                [
                    w.label(s.low.map(money), { class: 'low' }),
                    w.progress(s.price, {
                        min: s.low,
                        max: s.high,
                        hexpand: true,
                        valign: 'center',
                    }),
                    w.label(s.high.map(money), { class: 'high' }),
                ],
                { class: 'range' },
            ),
            w.row([
                w.facts(
                    [
                        ['Previous close', s.previous_close.map(money)],
                        ['After hours', after],
                    ],
                    { key: ([caption]) => caption, hexpand: true },
                ),
                w.button(YAHOO, {
                    class: 'yahoo',
                    tooltip: 'Open on Yahoo Finance',
                    valign: 'center',
                    on_click: open_page,
                }),
            ]),
        ],
        { class: 'details' },
    );
}
