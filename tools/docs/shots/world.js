// The dummy world every docs screenshot is taken in: one consistent set of fake daemons, so the
// pictures show plausible values and nothing of the machine they were taken on.
import { host } from 'lunebar:/lunebar/host.js';

export function install() {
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
