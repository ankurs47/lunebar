// The globals Lunebar's JS layer installs (js/lunebar/host.js, console.js) that ES2023 doesn't
// declare.
declare function setTimeout(
    fn: (...args: never[]) => void,
    ms?: number,
    ...args: unknown[]
): number;
declare function clearTimeout(handle: number | undefined): void;
declare function setInterval(
    fn: (...args: never[]) => void,
    ms?: number,
    ...args: unknown[]
): number;
declare function clearInterval(handle: number | undefined): void;
declare function queueMicrotask(fn: () => void): void;
declare const console: {
    log(...args: unknown[]): void;
    info(...args: unknown[]): void;
    debug(...args: unknown[]): void;
    warn(...args: unknown[]): void;
    error(...args: unknown[]): void;
    trace(...args: unknown[]): void;
    time(label?: string): void;
    timeEnd(label?: string): void;
};
