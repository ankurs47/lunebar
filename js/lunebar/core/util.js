// Small zero-dependency helpers shared by config validation, checks, services and dropdowns.

/** An error in the config, reported as `file: message` with no stack. */
export class ConfigError extends Error {}

/**
 * A read-only view of `target` that hands any other name to `get` (which may throw, with
 * `did_you_mean`). Symbols, `then` and `toJSON` pass by, so awaiting it, JSON and the console work.
 *
 * @param {object} target
 * @param {(name: string) => unknown} get
 */
export function read_only(target, get) {
    return new Proxy(target, {
        get(t, name, receiver) {
            if (typeof name === 'symbol' || name in t) return Reflect.get(t, name, receiver);
            return name === 'then' || name === 'toJSON' ? undefined : get(name);
        },
        set: () => false,
        defineProperty: () => false,
    });
}

/**
 * ` (did you mean 'x'?)` for the candidate a typo most likely meant; empty if none is close.
 *
 * @param {string} word
 * @param {string[]} candidates
 */
export function did_you_mean(word, candidates) {
    const near = closest(word, candidates);
    return near === null ? '' : ` (did you mean '${near}'?)`;
}

/**
 * The candidate a typo most likely meant, or null if none is close.
 *
 * @param {string} word
 * @param {string[]} candidates
 */
function closest(word, candidates) {
    const limit = Math.max(1, Math.floor(word.length / 3));
    let best = null;
    let best_distance = limit + 1;
    for (const candidate of candidates) {
        const d = distance(word, candidate);
        if (d < best_distance) [best, best_distance] = [candidate, d];
    }
    return best;
}

/**
 * Edit distance, counting a swap of neighbours as one edit (`positon` for `position`).
 *
 * @param {string} s
 * @param {string} t
 */
function distance(s, t) {
    const d = Array.from({ length: s.length + 1 }, (_, i) => [i, ...Array(t.length).fill(0)]);
    for (let j = 1; j <= t.length; j++) d[0][j] = j;
    for (let i = 1; i <= s.length; i++) {
        for (let j = 1; j <= t.length; j++) {
            const cost = s[i - 1] === t[j - 1] ? 0 : 1;
            d[i][j] = Math.min(
                d[i - 1][j] + 1,
                d[i][j - 1] + 1,
                d[i - 2]?.[j - 2] !== undefined &&
                    i > 1 &&
                    j > 1 &&
                    s[i - 1] === t[j - 2] &&
                    s[i - 2] === t[j - 1]
                    ? d[i - 2][j - 2] + 1
                    : d[i - 1][j - 1] + cost,
                d[i - 1][j - 1] + cost,
            );
        }
    }
    return d[s.length][t.length];
}

/**
 * Whether `value` is an object literal (or `Object.create(null)`), not an array, class instance
 * or widget.
 *
 * @param {unknown} value
 * @returns {value is Record<string, any>}
 */
export function is_plain_object(value) {
    if (typeof value !== 'object' || value === null) return false;
    const proto = Object.getPrototypeOf(value);
    return proto === Object.prototype || proto === null;
}

/**
 * What a value is, for messages: `a string`, `an array`, `null`.
 *
 * @param {unknown} value
 */
export function a(value) {
    if (value === null) return 'null';
    if (Array.isArray(value)) return 'an array';
    const type = typeof value;
    return /^[aeiou]/.test(type) ? `an ${type}` : `a ${type}`;
}

/**
 * `v` as an argument error names it: `'x'` as `the string "x"`, numbers/booleans as themselves,
 * everything else via `a(v)`.
 *
 * @param {unknown} v
 */
export function describe(v) {
    if (typeof v === 'string') return `the string ${JSON.stringify(v)}`;
    if (typeof v === 'number' || typeof v === 'boolean') return String(v);
    return a(v);
}
