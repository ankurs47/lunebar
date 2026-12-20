// shot: panel
import { state, w } from 'lunebar';

const apps = state([
    { id: 'a', name: 'Files' },
    { id: 'b', name: 'Terminal' },
    { id: 'c', name: 'Browser' },
]);
export default w.strip(apps, (a) => w.chip(a.name), { key: 'id' });
