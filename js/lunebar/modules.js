// Loading modules from the config folder.
import Gio from 'gi://Gio';
import Lunebar from 'gi://Lunebar';

const host = Lunebar.Host.get_default();

/** The config folder's path. */
export const config_dir = host.config_dir;

/**
 * Imports `path`, resolved against the config folder (not the calling file), or returns `null`
 * when the file doesn't exist. Any other failure, such as a syntax error in the file, rejects. The
 * path is watched even while the file is missing, so creating it later restarts the bar.
 *
 * @param {string} path relative to the config folder, or absolute
 * @returns {Promise<Record<string, any> | null>} the module's namespace object
 */
export async function try_import(path) {
    const file = Gio.File.new_for_path(config_dir).resolve_relative_path(path);
    host.track_module(file.get_path());
    if (!file.query_exists(null)) return null;
    return import(file.get_uri());
}
