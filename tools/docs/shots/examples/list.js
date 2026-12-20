// shot: panel
import { state, w } from 'lunebar';

const devices = state([
    { id: 'a', name: 'Headphones' },
    { id: 'b', name: 'Speakers' },
    { id: 'c', name: 'HDMI' },
]);
export default w.list(devices, (d) => w.item({ title: d.name }), {
    key: 'id',
    empty: 'No devices',
});
