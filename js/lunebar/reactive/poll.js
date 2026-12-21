// `bar.poll` (api.md, "Time and polling"): a signal of a function's latest result, re-run every
// interval while something reads it, and when what it read before its first `yield` changes.
// Stopped, it keeps its last value; read again when that value is older than the interval, it
// runs at once. Runs never overlap, and a failure keeps the last value, is logged once per run of
// failures, and is the `error` signal until a run succeeds. It is an async derive
// (async_derive.js) paced by a `Schedule` (schedule.js).

import { exec } from '../io/exec.js';
import { argument, argument_error, check_options, interval } from '../validate/arguments.js';
import { any, boolean, duration, is_command, string } from '../validate/checks.js';
import { parse_check, parser } from '../validate/parse.js';
import { AsyncDerive } from './async_derive.js';
import { Schedule } from './schedule.js';

/**
 * `bar.poll(every, fn, { init, align, linger })`, or `bar.poll(every, cmd, { ..., parse, pick })`:
 * a command's stdout, parsed (`parse`) or reduced by jq (`pick`).
 *
 * @param {number | string} every
 * @param {(() => unknown) | string[]} fn
 * @param {{ init?: any, align?: boolean, linger?: number | string,
 *   parse?: import('../validate/parse.js').Parse, pick?: string }} [opts]
 */
export function poll(every, fn, opts = {}) {
    argument('bar.poll', interval, every, 'the interval');
    argument('bar.poll', work, fn, 'what to run');
    if (is_command(fn)) {
        const given = check_options('bar.poll', COMMAND_OPTIONS, opts);
        return polled(every, command_run(fn, given), given);
    }
    return polled(every, fn, check_options('bar.poll', OPTIONS, opts));
}

/**
 * @param {number | string} every
 * @param {() => unknown} run
 * @param {{ init?: any, align?: boolean, linger?: number | string }} opts
 */
function polled(every, run, { init, align = false, linger }) {
    const schedule = new Schedule(every, align);
    return new AsyncDerive(run, { init, linger, schedule, what: 'a poll' });
}

const OPTIONS = { init: any, align: boolean, linger: duration };
const COMMAND_OPTIONS = { ...OPTIONS, parse: parse_check, pick: string };

/** @type {import('../validate/checks.js').Check} */
const work = (v) =>
    typeof v === 'function' || is_command(v) ? null : "a function, or a command like ['nproc']";

/**
 * A poll's function for a command: its output, picked or parsed.
 *
 * @param {string[]} cmd
 * @param {{ parse?: import('../validate/parse.js').Parse, pick?: string }} opts
 */
function command_run(cmd, { parse, pick }) {
    if (parse !== undefined && pick !== undefined) {
        throw argument_error('bar.poll', 'give parse or pick, not both');
    }
    const read = parser(parse);
    // One wait, so `async` keeps the run's owner for the call that matters.
    return async () => {
        const result = await exec(cmd, { pick });
        return pick !== undefined ? result.picked : read(result.stdout);
    };
}
