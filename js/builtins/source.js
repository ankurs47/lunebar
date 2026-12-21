// The service a built-in shows (builtins.md, "Common rules"): its `source` option, a fake in tests
// or a user's own service, else the built-in service, when the compositor has what it needs.
import { caps, check, svc } from '../lunebar/api.js';

/**
 * A `source` check: an object with a signal named `field`, in place of a built-in service.
 *
 * @template {string} F
 * @param {F} field
 * @returns {import('../lunebar/validate/checks.js').Check<{ [K in F]: import('../lunebar/reactive/signal.js').Signal }
 *   & Record<string, unknown>>}
 */
export const service_with = (field) => (v) =>
    typeof v === 'object' && v !== null && check.signal(Reflect.get(v, field)) === null
        ? null
        : `a service with ${field}`;

/**
 * `source`, else `svc[name]` when `bar.caps` has each of `needs`; null when it hasn't, and the
 * built-in builds nothing.
 *
 * @template {keyof import('../lunebar/services/svc.js').Services} N
 * @param {import('../lunebar/services/svc.js').Services[N] | undefined} source
 * @param {N} name
 * @param {(keyof typeof caps)[]} [needs]
 * @returns {import('../lunebar/services/svc.js').Services[N] | null}
 */
export function service_of(source, name, needs = []) {
    if (source !== undefined) return source;
    return needs.every((c) => caps[c]) ? svc[name] : null;
}

/** @param {unknown} v */
export const command_or_null = (v) =>
    v === null || check.command(v) === null
        ? null
        : "a command like ['nm-connection-editor'], or null";
