// The last error each custom service logged, for `lunebar msg services`: what ran under its owner
// and threw, which is otherwise only a line in the log.

/**
 * @typedef {object} ServiceError
 * @property {number} at when, in milliseconds since the epoch
 * @property {string} text `file:line` when known, then the error's first line
 */

/** @type {Map<string, ServiceError>} */
const last = new Map();

/**
 * Notes that the custom service `service` logged the error `message` at `file:line`.
 *
 * @param {string} service
 * @param {string | null} file already shown relative to the config folder
 * @param {number} line
 * @param {string} message
 */
export function record_service_error(service, file, line, message) {
    const first = message.split('\n', 1)[0];
    const at = file ? `${file}${line > 0 ? `:${line}` : ''}: ` : '';
    last.set(service, { at: Date.now(), text: `${at}${first}` });
}

/**
 * The last error `service` logged, or null.
 *
 * @param {string} service
 * @returns {ServiceError | null}
 */
export function last_service_error(service) {
    return last.get(service) ?? null;
}
