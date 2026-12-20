// shot: panel
import { w } from 'lunebar';

// Marks become block classes; 70 and over is a warning.
export default w.column([w.progress(35), w.progress(82, { marks: { warning: 70 } })], {
    gap: 'md',
});
