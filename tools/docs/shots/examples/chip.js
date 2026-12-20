// shot: panel
import { w } from 'lunebar';

export default w.row([
    w.chip('All'),
    w.chip('Unread', { icon: 'mail-unread-symbolic' }),
    w.chip('Starred', { on_click() {} }),
]);
