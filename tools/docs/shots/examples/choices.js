// shot: panel
import { state, w } from 'lunebar';

export default w.choices(state('dark'), ['light', 'dark', 'auto'], {
    names: { light: 'Light', dark: 'Dark', auto: 'Auto' },
});
