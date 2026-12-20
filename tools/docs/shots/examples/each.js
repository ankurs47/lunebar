// shot: panel
import { state, w } from 'lunebar';

const files = state([
    { id: 1, name: 'init.js' },
    { id: 2, name: 'style.css' },
    { id: 3, name: 'themes/' },
]);
export default w.column(w.each(files, (file) => w.item({ title: file.name }), { key: 'id' }));
