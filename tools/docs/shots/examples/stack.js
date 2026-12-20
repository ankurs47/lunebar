// shot: panel
import { state, w } from 'lunebar';

const page = state('b');
export default w.column([
    w.choices(page, ['a', 'b', 'c'], { names: { a: 'Page A', b: 'Page B', c: 'Page C' } }),
    w.stack(page, {
        a: w.label('First page'),
        b: w.label('Second page'),
        c: w.label('Third page'),
    }),
]);
