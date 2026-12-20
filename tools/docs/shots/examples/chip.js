// shot: panel
import { w } from 'lunebar';

export default w.row([
    w.chip('All'),
    w.chip('Favorites', { icon: 'starred-symbolic' }),
    w.chip('Recent', { on_click() {} }),
]);
