// Errors in config code that Lunebar called (a derive, an effect, a cleanup), logged at their file
// and line under the source `config`. The error widget and `.error` on widgets come with #91.
import Gio from 'gi://Gio';
import Lunebar from 'gi://Lunebar';

const config_dir = Gio.File.new_for_path(Lunebar.Runtime.get_default().config_dir);

/**
 * Logs `e`, thrown or rejected by `what` (`'an effect'`). An `AbortError` is the expected end of a
 * cancelled call, not a failure, so it isn't logged.
 *
 * @param {unknown} e
 * @param {string} what
 */
export function report(e, what) {
    if (e instanceof Error && e.name === 'AbortError') return;
    const error = e instanceof Error ? e : null;
    const file = error?.fileName ? display_name(error.fileName) : null;
    const stack = error?.stack ? `\n${error.stack}`.trimEnd() : '';
    const message = `${what} threw ${error ? String(error) : String(e)}${stack}`;
    Lunebar.Log.console(
        Lunebar.LogLevel.ERROR,
        'config',
        null,
        file,
        error?.lineNumber ?? 0,
        message,
    );
}

/**
 * A module's path relative to the config folder when it's inside it (`widgets/github.js`).
 *
 * @param {string} uri
 */
export function display_name(uri) {
    if (!uri.includes('://')) return uri;
    const file = Gio.File.new_for_uri(uri);
    return config_dir.get_relative_path(file) ?? file.get_path() ?? uri;
}
