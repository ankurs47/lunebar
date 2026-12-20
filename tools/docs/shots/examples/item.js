// shot: panel
import { w } from 'lunebar';

export default w.column([
    w.item({
        icon: 'network-wireless-symbolic',
        title: 'Home',
        subtitle: 'Connected',
        trailing: '72%',
    }),
    w.item({
        icon: 'network-wireless-symbolic',
        title: 'Cafe Aroma',
        subtitle: 'Open',
        selected: true,
    }),
    w.item({
        icon: 'network-wireless-symbolic',
        title: 'Neighbour',
        subtitle: 'Out of range',
        tone: 'danger',
    }),
]);
