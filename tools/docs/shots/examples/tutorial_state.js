// shot: bar
import { state, w } from 'lunebar';

const failures = state(2);
export default w.button(() => `${failures.get()} failing`, {
    on_click: () => failures.set(failures.get() + 1),
});
