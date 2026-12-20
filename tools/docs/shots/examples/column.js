// shot: panel
import { w } from 'lunebar';

export default w.column(
    [w.text('Disk', { role: 'title' }), w.label('412 GB of 512 GB used'), w.progress(80)],
    { gap: 'md' },
);
