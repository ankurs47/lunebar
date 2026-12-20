// shot: panel
import { state, w } from 'lunebar';

export default w.cycle(state('balanced'), ['power-saver', 'balanced', 'performance'], {
    names: { 'power-saver': 'Saver', balanced: 'Balanced', performance: 'Performance' },
    icons: {
        'power-saver': 'battery-level-80-symbolic',
        balanced: 'power-profile-balanced-symbolic',
        performance: 'power-profile-performance-symbolic',
    },
});
