// Lunebar's own `lunebar msg` commands that JS answers (ipc.md): `open|close|toggle <name>
// [--output <o>]` through `bar.dropdown`. The host delivers each as `(name | null, { output? })`.

import { subscribe } from '../core/host.js';
import { dropdowns } from '../helpers/dropdowns.js';
import { answer } from '../io/ipc_answer.js';
import { describe_services } from '../services/custom.js';

/** @type {Record<string, (...args: any[]) => unknown>} */
const OTHER = {
    // The custom services, which the host's `services` command adds to the built-ins'.
    custom_services: describe_services,
};

/** @type {Record<string, (name: string | null, target: import('../helpers/dropdowns.js').Target) => void>} */
const COMMANDS = {
    open: (name, target) => dropdowns.open(name ?? '', target),
    close: (name, target) => dropdowns.close(name ?? undefined, target),
    toggle: (name, target) => dropdowns.toggle(name ?? '', target),
};

/**
 * Answers the commands for as long as `owner` lives: the runtime's root, at boot.
 *
 * @param {import('../reactive/owner.js').Owner} owner
 */
export function serve_commands(owner) {
    for (const [command, fn] of Object.entries({ ...COMMANDS, ...OTHER })) {
        subscribe(owner, 'ipc_command', [command], (_kind, { request, args }) =>
            answer(owner, fn, request, args),
        );
    }
}
