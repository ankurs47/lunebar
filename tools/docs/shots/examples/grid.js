// shot: panel
import { w } from 'lunebar';

export default w.grid(
    ['CPU', '23%', 'Memory', '6.1 GB', 'Swap', '0 B', 'Load', '0.42'].map((t, i) =>
        w.label(t, { emphasis: i % 2 ? 'strong' : 'dim' }),
    ),
    { columns: 2, gap: 'md' },
);
