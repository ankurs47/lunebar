// The calendar's month (builtins.md, `w.clock`): cells from the first weekday, other months'
// days and weekends marked, ISO week numbers, the first weekday read from `locale`, and the clock's
// `calendar` option checked.
import { assert_eq, run, test, thrown } from './harness.js';

const { format, w } = await import('lunebar');
const { calendar_option, day_of, first_weekday_of, iso_week, month_cells } = await import(
    'lunebar:/lunebar/builtins/calendar.js'
);

const DECEMBER_2026 = 2026 * 12 + 11;
const TODAY = day_of('2026-12-10');

/** A weekday's short name cut to two letters, as the headings show it. @param {string} date */
const two_letters = (date) => [...format.time(date, '%a')].slice(0, 2).join('');

/** @param {import('lunebar:/lunebar/builtins/calendar.js').Cell[]} cells */
const days = (cells) => cells.filter((c) => c.kind === 'day');

test('a month from Monday: the weeks the month needs, from the Monday on or before the 1st', () => {
    const cells = month_cells(DECEMBER_2026, TODAY, 1, false);
    // December 2026 is five weeks: the sixth holds only January's days, so it's dropped.
    assert_eq(cells.length, 7 + 35);
    assert_eq(
        cells.map((c) => c.slot),
        cells.map((_, i) => i),
    );
    const headings = cells.slice(0, 7);
    assert_eq(headings[0].text, two_letters('2026-11-30'), 'Monday first');
    assert_eq(
        headings.map((c) => c.weekend),
        [false, false, false, false, false, true, true],
    );
    const shown = days(cells);
    assert_eq(
        [shown[0].text, shown[0].other, shown[1].text, shown[1].other],
        ['30', true, '1', false],
    );
    assert_eq([shown[34].text, shown[34].other], ['3', true], 'ends on Sunday 3 January');
    assert_eq(
        shown.filter((c) => c.today).map((c) => c.text),
        ['10'],
    );
    assert_eq([shown[5].weekend, shown[6].weekend, shown[7].weekend], [true, true, false]);
});

test('a month that runs into the sixth week keeps it', () => {
    // August 2026 starts on a Saturday and its 31st is the Monday of the sixth week.
    const cells = month_cells(2026 * 12 + 7, TODAY, 1, false);
    assert_eq(cells.length, 7 + 42);
    const shown = days(cells);
    assert_eq([shown[0].text, shown[35].text], ['27', '31'], '27 July to 31 August');
});

test('a month from Sunday starts on the Sunday before', () => {
    const cells = month_cells(DECEMBER_2026, TODAY, 7, false);
    assert_eq(cells[0].text, two_letters('2026-11-29'));
    assert_eq([cells[0].weekend, cells[6].weekend], [true, true]);
    assert_eq(days(cells)[0].text, '29');
});

test('a month starting on the first weekday has no days before it', () => {
    // February 2027 starts on a Monday.
    const first = days(month_cells(2027 * 12 + 1, TODAY, 1, false))[0];
    assert_eq([first.text, first.other], ['1', false]);
});

test('week numbers lead each row: ISO, of the row’s Thursday', () => {
    const cells = month_cells(DECEMBER_2026, TODAY, 1, true);
    assert_eq(cells.length, 8 * 6, 'the heading and five weeks');
    assert_eq(cells[0].kind, 'corner');
    const weeks = cells.filter((c) => c.kind === 'week').map((c) => c.text);
    assert_eq(weeks, ['49', '50', '51', '52', '53']);
    assert_eq(
        cells.slice(8).map((c) => c.kind === 'week'),
        cells.slice(8).map((_, i) => i % 8 === 0),
    );
});

test('ISO weeks across a year’s end', () => {
    assert_eq(iso_week(day_of('2026-12-28')), 53, '2026 starts on a Thursday');
    assert_eq(iso_week(day_of('2027-01-03')), 1, 'a Sunday row: its Thursday is 7 January');
    assert_eq(iso_week(day_of('2024-12-30')), 1, 'Monday 30 December 2024 is in 2025’s week 1');
});

test('the first weekday from `locale week-1stday first_weekday`', () => {
    assert_eq(first_weekday_of('19971130\n1\n'), 7, 'glibc’s en_US: Sunday');
    assert_eq(first_weekday_of('19971130\n2\n'), 1, 'de_DE: Monday');
    assert_eq(first_weekday_of('19971201\n1\n'), 1, 'a Monday base');
    assert_eq(first_weekday_of('19971130\n7\n'), 6, 'Saturday');
    for (const bad of ['', 'locale: unknown', '19971130\n0', '19971130\n8', '1997-11-30\n1']) {
        assert_eq(first_weekday_of(bad), null, JSON.stringify(bad));
    }
});

test('the clock’s calendar option: false, or the calendar’s options', () => {
    assert_eq(calendar_option(false), null);
    assert_eq(calendar_option({ week_numbers: true, seconds: false, first_weekday: 7 }), null);
    for (const bad of [true, { first_weekday: 0 }, { seconds: 'no' }, { timezone: 'UTC' }]) {
        assert_eq(calendar_option(bad) !== null, true, JSON.stringify(bad));
    }
    assert_eq(
        thrown(() => w.clock({ calendar: { first_weekday: 8 } })).message,
        "w.clock: 'calendar': expected { week_numbers, seconds, first_weekday }, or false, got an object",
    );
});

await run();
