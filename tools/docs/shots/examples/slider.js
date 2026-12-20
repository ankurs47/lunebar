// shot: panel
import { state, w } from 'lunebar';

const volume = state(65);
export default w.panel({
    title: 'Sound',
    body: [
        w.row([w.label('Volume'), w.slider(volume, { orientation: 'horizontal', hexpand: true })]),
        w.row([
            w.label('Balance'),
            w.slider(state(50), { orientation: 'horizontal', hexpand: true }),
        ]),
    ],
});
