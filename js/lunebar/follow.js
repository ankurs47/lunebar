// `bar.follow` (api.md, "Processes, sockets and files"): a signal of the latest message of a
// long-running command, such as `swaync-client --subscribe-waybar`. The command runs only while
// something reads the signal and restarts with backoff when it exits; state, not events, so
// messages that arrive in one flush collapse to the last (`bar.process` keeps every one).

import { check_options } from './arguments.js';
import { any, duration, is_command } from './checks.js';
import { parse_check, parser } from './parse.js';
import { report } from './report.js';
import { source } from './source.js';
import { process } from './streams.js';

const OPTIONS = { init: any, parse: parse_check, linger: duration };

/**
 * `bar.follow(cmd, { init, parse, linger })`: each stdout line, parsed, is the signal's value. A
 * line that doesn't parse is reported and skipped.
 *
 * @param {string[]} cmd
 * @param {{ init?: unknown, parse?: import('./parse.js').Parse, linger?: number | string }}
 *   [opts] `linger`: seconds it keeps running after the last reader goes
 */
export function follow(cmd, opts = {}) {
    if (!is_command(cmd)) {
        throw new Error("bar.follow: the command as a list of strings, ['swaync-client', '-s']");
    }
    const { init = null, parse, linger = 0 } = check_options('bar.follow', OPTIONS, opts);
    const read = parser(parse, 'bar.follow');
    const what = `bar.follow ${cmd[0]}`;
    return source(
        (set) => {
            process(cmd, {
                restart: true,
                on_line: (/** @type {string} */ line) => {
                    try {
                        set(read(line));
                    } catch (e) {
                        report(e, what);
                    }
                },
            });
        },
        { init, linger },
    );
}
