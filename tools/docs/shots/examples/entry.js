// shot: panel
import { state, w } from 'lunebar';

export default w.column([
    w.entry(state(''), { placeholder: 'Search' }),
    w.entry(state('hunter2'), { password: true }),
]);
