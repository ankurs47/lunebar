// shot: panel
import { w } from 'lunebar';

export default w.row([
    w.button('Default', { on_click() {} }),
    w.button('Tinted', { variant: 'tinted', tone: 'accent', on_click() {} }),
    w.button('Filled', { variant: 'filled', tone: 'success', on_click() {} }),
    w.button('Outline', { variant: 'outline', tone: 'danger', on_click() {} }),
]);
