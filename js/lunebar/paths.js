// Paths and module names (architecture.md, "The JS engine"): config modules are absolute paths,
// built-ins are `lunebar:/<path>`. Plain string work, with the config folder from the host.
import { host } from './host.js';

/**
 * What the bar runs in.
 *
 * @type {{ version: string, config_dir: string, home_dir: string, hostname: string,
 *   test_file: string | null, display: boolean }}
 */
export const info = host.info();

/** The prefix of built-in modules' names. */
export const BUILT_IN = 'lunebar:/';

/**
 * `path` without `.` and `..` segments or repeated slashes.
 *
 * @param {string} path
 */
export function normalize(path) {
    /** @type {string[]} */
    const parts = [];
    for (const part of path.split('/')) {
        if (part === '' || part === '.') continue;
        if (part === '..') parts.pop();
        else parts.push(part);
    }
    return `${path.startsWith('/') ? '/' : ''}${parts.join('/')}`;
}

/**
 * `path` resolved against the folder `base`: absolute paths stay, `~/` is the home folder.
 *
 * @param {string} base
 * @param {string} path
 */
export function resolve(base, path) {
    if (path === '~' || path.startsWith('~/')) return normalize(info.home_dir + path.slice(1));
    if (path.startsWith('/')) return normalize(path);
    return normalize(`${base}/${path}`);
}

/**
 * `path` relative to the folder `root` when it's inside it, else null.
 *
 * @param {string} root
 * @param {string} path
 * @returns {string | null}
 */
export function relative(root, path) {
    const prefix = root.endsWith('/') ? root : `${root}/`;
    return path.startsWith(prefix) ? path.slice(prefix.length) : null;
}

/**
 * A module's name as messages show it: relative to the config folder when inside it
 * (`widgets/github.js`), `builtin/clock.js` for a built-in, else as it is.
 *
 * @param {string} name a module name or file path
 */
export function display_name(name) {
    if (name.startsWith(BUILT_IN)) return `builtin/${name.slice(BUILT_IN.length)}`;
    const path = name.startsWith('file://')
        ? decodeURIComponent(name.slice('file://'.length))
        : name;
    return relative(info.config_dir, path) ?? path;
}
