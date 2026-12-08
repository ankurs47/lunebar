// `bar.secret` (api.md, "Secrets"): a secret from the keyring, else from the config folder's
// `secrets/` file, which only its owner may read. Never logged; ends with its owner.
import { abortable } from './abortable.js';
import { call } from './host.js';

/**
 * `name`'s secret; rejects when neither the keyring nor `secrets/<name>` has it.
 *
 * @param {string} name one path component, such as `'gh_token'`
 * @returns {Promise<string>}
 */
export function secret(name) {
    if (typeof name !== 'string') return Promise.reject(new Error('secret: the name as a string'));
    return abortable((token) => call('secret', name, token));
}
