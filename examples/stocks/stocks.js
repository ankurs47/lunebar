// A stock watchlist from Yahoo Finance. The bar shows one stock at a time, the next each minute
// (scroll to move through them); its dropdown has a row per stock, and a row's click opens its
// day: chart, range, previous close, after-hours price and a button to its Yahoo Finance page.
//
// Copy this folder into ~/.config/lunebar, then in init.js:
//   import { stocks } from './stocks/stocks.js';
//   center: [stocks({ symbols: ['AAPL', 'NVDA'] })],
// and in style.css: @import url("stocks/stocks.css");  // only Yahoo's brand purple

import { check, derive, dropdown, format, http, icon, poll, spawn, state, w } from 'lunebar';

const SYMBOLS = ['AAPL', 'AMZN', 'GOOGL', 'META', 'MSFT', 'NVDA', 'TSLA'];
const SPARK = 'https://query1.finance.yahoo.com/v7/finance/spark';
const CHART = icon.glyph(0xf0128, 'utilities-system-monitor-symbolic');
const YAHOO = icon.glyph(0xf19e, 'web-browser-symbolic'); // Font Awesome's Yahoo logo

const money = (x) => x.toFixed(2);
const percent = (x) => `${x >= 0 ? '+' : '−'}${Math.abs(x).toFixed(2)}%`;
const trend = (change) => (change >= 0 ? 'up' : 'down');
// A change's meaning as a tone: up or down are its only hues, so the graph and change text follow
// the row's tone and no CSS names a stock.
const tone = (change) => (change >= 0 ? 'success' : 'danger');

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
        // The shown quote's change as a tone: the row takes it, so its graph and change follow.
        const day_tone = () => tone(quote.get().change);
        return w.row(
            [
                w.title(
                    quote.map((q) => q.symbol),
                    { emphasis: 'dim' },
                ),
                w.label(quote.map((q) => money(q.price))),
                w.graph(
                    quote.map((q) => q.closes),
                    {
                        reference: quote.map((q) => q.previous_close),
                        smooth: true,
                        valign: 'center',
                        min_width: 44,
                    },
                ),
                w.title(
                    quote.map((q) => percent(q.change)),
                    { tone: day_tone },
                ),
            ],
            {
                class: quote.map((q) => trend(q.change)),
                tone: day_tone,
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
    const market = () => (trading(quotes.get(), clock.get()) ? 'Open' : 'Closed');
    return w.column(
        [
            w.header('Watchlist', {
                icon: CHART,
                subtitle: quotes.updated.map((t) => `Yahoo Finance · ${format.time(t, '%H:%M')}`),
                pill: w.chip(market, { tone: () => (market() === 'Open' ? 'success' : 'neutral') }),
            }),
            w.column([w.each(quotes, (s) => stock(s, opened), { key: 'symbol' })], {
                class: 'quotes',
                spacing: 2,
            }),
        ],
        { class: 'watchlist', status: quotes, spacing: 8, min_width: 340 },
    );
}

// `s` is a quote as w.each gives it: a signal per field.
function stock(s, opened) {
    const open = () => opened.get() === s.symbol.get();
    const change_tone = () => tone(s.change.get());
    // The summary row; the button around it is the row's control, which opens and closes the day.
    const summary = w.row(
        [
            w.column(
                [w.title(s.symbol, { xalign: 0 }), w.note(s.name, { xalign: 0, max_chars: 18 })],
                { hexpand: true },
            ),
            w.graph(s.closes, {
                reference: s.previous_close,
                smooth: true,
                valign: 'center',
                min_width: 72,
                min_height: 26,
                tone: change_tone,
            }),
            w.column(
                [
                    w.title(s.price.map(money), { xalign: 1 }),
                    w.chip(s.change.map(percent), {
                        tone: change_tone,
                        variant: 'filled',
                        halign: 'end',
                        min_width: 64,
                    }),
                ],
                { spacing: 2 },
            ),
        ],
        { spacing: 14 },
    );
    return w.column(
        [
            w.button(summary, {
                class: 'summary',
                size: 'md',
                on_click: () => opened.set(open() ? null : s.symbol.peek()),
            }),
            w.revealer(open, day(s), { transition: 'slide_down' }),
        ],
        {
            class: ['stock', s.change.map(trend), { open }],
            surface: () => (open() ? 'panel' : 'none'),
        },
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
            w.graph(s.closes, {
                kind: 'area',
                reference: s.previous_close,
                smooth: true,
                min_height: 72,
            }),
            w.row(
                [
                    w.note(s.low.map(money)),
                    w.progress(s.price, {
                        min: s.low,
                        max: s.high,
                        hexpand: true,
                        valign: 'center',
                        tone: () => tone(s.change.get()),
                    }),
                    w.note(s.high.map(money)),
                ],
                { class: 'range', spacing: 8 },
            ),
            w.row([
                w.facts(
                    [
                        ['Previous close', s.previous_close.map(money)],
                        ['After hours', after],
                    ],
                    { key: ([caption]) => caption, hexpand: true, size: 'sm' },
                ),
                w.button(YAHOO, {
                    class: 'yahoo',
                    tooltip: 'Open on Yahoo Finance',
                    valign: 'center',
                    on_click: open_page,
                }),
            ]),
        ],
        { class: 'details', spacing: 6 },
    );
}
