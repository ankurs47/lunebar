// shot: panel
import { state, w } from 'lunebar';

export default w.row([
    w.toggle(state(true), {
        icons: ['network-wireless-offline-symbolic', 'network-wireless-symbolic'],
        label: 'Wi-Fi',
    }),
    w.toggle(state(false), {
        icons: ['bluetooth-disabled-symbolic', 'bluetooth-active-symbolic'],
        label: 'Bluetooth',
    }),
]);
