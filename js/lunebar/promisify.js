// Vala `async` methods as Promises (services.md, "Methods: sync or async"). Vala compiles one into
// `name(..., callback)` and `name_finish(result)`; GJS doesn't turn those into a Promise itself, so
// every pair in the API is wrapped once, when the JS layer loads: `await device.pair()`.
import Gio from 'gi://Gio';

const FINISH = '_finish';

/**
 * Wraps every async method of `namespace` (`Lunebar`): functions of the namespace, and the static
 * and instance methods of its classes and interfaces. Wrapped methods still take a callback when
 * given one.
 *
 * @param {Record<string, any>} namespace
 */
export function promisify_namespace(namespace) {
    promisify_members(namespace);
    // Names, not Object.values: GJS defines a namespace's classes as non-enumerable properties.
    for (const name of Object.getOwnPropertyNames(namespace)) {
        const value = namespace[name];
        if (typeof value !== 'function') continue;
        promisify_members(value);
        if (value.prototype) promisify_members(value.prototype);
    }
}

/**
 * Wraps each method of `target` that has a `_finish` partner.
 *
 * @param {Record<string, any>} target
 */
function promisify_members(target) {
    for (const finish of Object.getOwnPropertyNames(target)) {
        if (!finish.endsWith(FINISH)) continue;
        const name = finish.slice(0, -FINISH.length);
        if (typeof target[name] === 'function') Gio._promisify(target, name, finish);
    }
}
