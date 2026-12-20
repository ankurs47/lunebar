// shot: panel
import { w } from 'lunebar';

export default w.column([
    w.label('A plain label'),
    w.label('<b>Bold</b> and <i>italic</i> markup', { markup: true }),
    w.label('Dim text', { emphasis: 'dim' }),
    w.label('A tone', { tone: 'accent' }),
]);
