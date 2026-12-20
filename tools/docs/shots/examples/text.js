// shot: panel
import { w } from 'lunebar';

export default w.column([
    w.text('Display', { role: 'display' }),
    w.text('Title', { role: 'title' }),
    w.text('Body text reads at the regular size.', { role: 'body' }),
    w.text('Detail is smaller and quieter.', { role: 'detail' }),
]);
