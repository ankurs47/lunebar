// `bar.secret` (api.md, "Secrets"): a secret from the keyring, else from the config folder's
// `secrets/` file, which only its owner may read. Never logged; ends with its owner.

import { request } from '../core/host.js';
import { current_owner } from '../reactive/owner.js';
import { argument } from '../validate/arguments.js';

/**
 * `name`'s secret; `null` when neither the keyring nor `secrets/<name>` has it. Rejects when the
 * keyring fails with no file to fall back on, or the file is readable by others.
 *
 * @param {string} name one path component, such as `'gh_token'`
 * @returns {Promise<string | null>}
 */
export function secret(name) {
    argument('bar.secret', SECRET_NAME, name);
    return request(current_owner(), 'secret', name);
}

/**
 * One path component, as the host also checks.
 *
 * @type {import('../validate/checks.js').Check}
 */
const SECRET_NAME = (v) =>
    typeof v === 'string' && v !== '' && v !== '.' && v !== '..' && !v.includes('/')
        ? null
        : "a name such as 'gh_token': one path component";
