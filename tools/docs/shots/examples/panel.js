// shot: panel
import { w } from 'lunebar';

export default w.panel({
    title: 'Wi-Fi',
    icon: 'network-wireless-symbolic',
    subtitle: '2 networks in range',
    body: [
        w.item({ title: 'Home', trailing: '72%' }),
        w.item({ title: 'Cafe Aroma', trailing: '80%' }),
    ],
    footer: w.button('Rescan', { on_click() {} }),
});
