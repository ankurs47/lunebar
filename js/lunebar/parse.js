// Named parsers (api.md, "Processes, sockets and files"): the `parse` option of `bar.poll` with a
// command and `bar.follow`. A name for the usual shapes, or a function of the text.

/** @typedef {'text' | 'json' | 'lines' | 'number' | ((text: string) => unknown)} Parse */

/** @type {Record<string, (text: string) => unknown>} */
const NAMED = {
    text: (text) => text,
    json: (text) => JSON.parse(text),
    lines: (text) => text.split('\n').filter((line) => line !== ''),
    number: (text) => {
        const n = Number(text.trim());
        if (text.trim() === '' || Number.isNaN(n)) throw new Error(`not a number: '${text}'`);
        return n;
    },
};

/**
 * The function `parse` names; throws, naming `api`, for an unknown name.
 *
 * @param {Parse | undefined} parse
 * @param {string} api for the error: `'bar.follow'`
 * @returns {(text: string) => unknown}
 */
export function parser(parse, api) {
    if (parse === undefined) return NAMED.text;
    if (typeof parse === 'function') return parse;
    const named = NAMED[parse];
    if (!named) {
        throw new Error(`${api}: parse is 'json', 'lines', 'number', 'text' or a function`);
    }
    return named;
}
