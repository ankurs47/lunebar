// `bar.follow` (api.md, "Processes, sockets and files"): a signal of the latest message of a
// long-running command, such as `swaync-client --subscribe-waybar`. The command runs only while
// something reads the signal and restarts with backoff when it exits; state, not events, so
// messages that arrive in one flush collapse to the last (`bar.process` keeps every one).

import { report } from '../core/report.js';
import { process } from '../io/streams.js';
import { argument, check_options } from '../validate/arguments.js';
import { any, command, duration } from '../validate/checks.js';
import { parse_check, parser } from '../validate/parse.js';
import { source } from './source.js';

const OPTIONS = { init: any, parse: parse_check, linger: duration };

/**
 * `bar.follow(cmd, { init, parse, linger })`: each stdout line, parsed, is the signal's value. A
 * line that doesn't parse is reported and skipped.
 *
 * @param {string[]} cmd
 * @param {{ init?: unknown, parse?: import('../validate/parse.js').Parse, linger?: number | string }}
 *   [opts] `linger`: seconds it keeps running after the last reader goes
 */
export function follow(cmd, opts = {}) {
    argument('bar.follow', command, cmd);
    const { init, parse, linger = 0 } = check_options('bar.follow', OPTIONS, opts);
    const read = parser(parse);
    const what = `bar.follow ${cmd[0]}`;
    return source(
        (set) => {
            process(cmd, {
                restart: true,
                on_message: (/** @type {string} */ line) => {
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
