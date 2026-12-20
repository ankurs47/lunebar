// shot: panel
import { icon, state, w } from 'lunebar';

export default w.row([
    w.counter(icon.bell, state(3)),
    w.counter('software-update-available-symbolic', state(12)),
    w.counter('software-update-available-symbolic', state(0)),
]);
