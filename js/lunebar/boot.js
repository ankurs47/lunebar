// The program a runtime runs: loads the user's init.js, else the built-in default (config.md), and
// hands the host the result: the bars (`BarProvider`) and the styles (`host.set_styles`). At
// startup, errors in the user's config are logged and the default runs; on a reload, the host keeps
// the previous runtime when this one fails (architecture.md, "Reload and errors").
import { BarProvider } from './bars.js';
import { serve_commands } from './commands.js';
import { theme_name } from './config.js';
import { host } from './host.js';
import { configure, DEFAULT_CONFIG, load_error_text, load_errors } from './load.js';
import { root } from './owner.js';
import { info } from './paths.js';
import { log_config } from './report.js';
import { bind } from './widgets/bind.js';

/**
 * The config that runs: the user's, or the default when it's missing or fails. A reload offers
 * no fallback: the host keeps the running config instead.
 *
 * @returns {Promise<import('./load.js').Configured & { name: string }>}
 */
async function boot() {
    const user = `${info.config_dir}/init.js`;
    if (host.file_exists(user)) {
        try {
            return { name: user, ...(await configure(user)) };
        } catch (e) {
            for (const { file, line, message } of load_errors(e)) {
                log_config('error', file, line, message);
            }
            if (host.is_reload()) throw e;
        }
    }
    return { name: DEFAULT_CONFIG, ...(await configure(DEFAULT_CONFIG)) };
}

boot().then(
    ({ name, specs, theme, base_style }) => {
        log_config('info', null, 0, `running ${name}`);
        // A signal's later names reach the host too; a bad one is logged and the theme stays.
        bind(root, theme, (t) => host.set_styles({ theme: theme_name(t), base_style }), 'theme');
        new BarProvider(specs).start();
        serve_commands(root);
        host.config_loaded(name);
    },
    (e) => {
        const message =
            e instanceof Error ? `${e.name}: ${e.message}\n${e.stack ?? ''}`.trimEnd() : String(e);
        log_config('error', null, 0, `no config loaded: ${message}`);
        // What `lunebar msg reload` prints.
        host.config_failed(load_error_text(e));
    },
);
