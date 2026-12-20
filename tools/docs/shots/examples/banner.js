// shot: panel
import { w } from 'lunebar';

export default w.column([
    w.banner('Connected', { tone: 'success' }),
    w.banner('Battery is low', { tone: 'warning' }),
    w.banner('Could not reach the server', { tone: 'danger' }),
]);
