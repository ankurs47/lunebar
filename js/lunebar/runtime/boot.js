// The program a runtime runs: loads the user's init.js, else the built-in default (config.md), and
// hands the host the result: the bars (`BarProvider`) and the styles (`host.set_styles`). At
// startup, errors in the user's config are logged and the default runs; on a reload, the host keeps
// the previous runtime when this one fails (architecture.md, "Reload and errors").

import { host } from '../core/host.js';
import { error_text, log_config } from '../core/report.js';
import { config_loaded, root } from '../reactive/owner.js';
import { bind } from '../widgets/runtime/bind.js';
import { BarProvider } from './bars.js';
import { serve_commands } from './commands.js';
import { theme_name } from './config.js';
import { configure, DEFAULT_CONFIG, load_error_text, load_errors, USER_CONFIG } from './load.js';

/**
 * The config that runs: the user's, or the default when it's missing or fails. A reload offers
 * no fallback: the host keeps the running config instead.
 *
 * `error` is the user's config's when the default runs in its place.
 *
 * @returns {Promise<import('./load.js').Configured & { name: string, error: string | null }>}
 */
async function boot() {
    const user = USER_CONFIG;
    /** @type {string | null} */
    let error = null;
    if (host.file_exists(user)) {
        try {
            return { name: user, error, ...(await configure(user)) };
        } catch (e) {
            for (const { file, line, message } of load_errors(e)) {
                log_config('error', file, line, message);
            }
            if (host.is_reload()) throw e;
            error = load_error_text(e);
        }
    }
    return { name: DEFAULT_CONFIG, error, ...(await configure(DEFAULT_CONFIG)) };
}

boot().then(
    ({ name, error, specs, theme, base_style, notify_errors }) => {
        log_config('info', null, 0, `running ${name}`);
        // A signal's later names reach the host too; a bad one is logged and the theme stays.
        bind(root, theme, (t) => host.set_styles({ theme: theme_name(t), base_style }), 'theme');
        new BarProvider(specs).start();
        serve_commands(root);
        host.config_loaded(name, { notify_errors, error });
        config_loaded();
    },
    (e) => {
        log_config('error', null, 0, `no config loaded: ${error_text(e)}`);
        // What `lunebar msg reload` prints.
        host.config_failed(load_error_text(e));
    },
);
