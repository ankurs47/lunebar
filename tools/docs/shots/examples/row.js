// shot: panel
import { w } from 'lunebar';

export default w.row(
    [w.icon('weather-clear-symbolic'), w.label('Clear'), w.label('21°C', { emphasis: 'dim' })],
    { gap: 'md' },
);
