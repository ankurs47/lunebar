// `w.stay_awake` (builtins.md): an open eye while the session is kept from idling, a closed one
// while not; `.selected` while on; a click toggles `svc.power.stay_awake`. Builds nothing without
// `bar.caps.stay_awake`.

import { icon, w } from '../lunebar/api.js';
import { service_of, service_with } from './source.js';

/** `w.stay_awake({ source })`. */
export const stay_awake = w.define('stay_awake', {
    options: { source: service_with('stay_awake') },
    fixed: ['source'],
    render(_, { source }) {
        const power = service_of(source, 'power', ['stay_awake']);
        if (!power) return null;
        return w.toggle(power.stay_awake, {
            icons: [icon.stay_awake_off, icon.stay_awake_on],
            tooltip: () =>
                power.stay_awake.get()
                    ? 'Staying awake · click to allow idling'
                    : 'Idling allowed · click to stay awake',
        });
    },
});
