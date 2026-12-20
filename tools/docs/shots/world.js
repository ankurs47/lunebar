// The dummy world every docs screenshot is taken in: one consistent set of fake daemons, so the
// pictures show plausible values and nothing of the machine they were taken on.
import { host } from 'lunebar:/lunebar/host.js';

// Saturday 14 March 2026, 09:41 UTC (shots.sh runs in UTC): the clock the bar sees, so a screenshot
// doesn't change with the day it was taken.
const NOW = Date.UTC(2026, 2, 14, 9, 41, 0);

function freeze_clock() {
    const Real = Date;
    class Frozen extends Real {
        /** @param {any[]} args */
        constructor(...args) {
            // @ts-expect-error a spread into Date's overloaded constructor
            super(...(args.length > 0 ? args : [NOW]));
        }

        static now() {
            return NOW;
        }
    }
    globalThis.Date = /** @type {DateConstructor} */ (
        /** @type {unknown} the one change: no arguments means NOW */ (Frozen)
    );
}

export function install() {
    freeze_clock();
    host.fake_battery({
        on_battery: true,
        display: { id: '/display', kind: 'battery', percent: 54, state: 'discharging', rate: 9.5 },
        devices: [
            { id: '/mouse', kind: 'mouse', name: 'MX Master', percent: 80, state: 'discharging' },
            {
                id: '/kbd',
                kind: 'keyboard',
                name: 'Keychron K3',
                percent: 15,
                state: 'discharging',
            },
        ],
    });
    host.fake_power({
        logind: true,
        profile: 'balanced',
        profiles: ['power-saver', 'balanced', 'performance'],
    });
}
