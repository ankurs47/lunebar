// shot: panel
import { state, w } from 'lunebar';

const mode = state('work');
export default w.column([
    w.choices(mode, ['work', 'play'], { names: { work: 'Work', play: 'Play' } }),
    w.match(mode, { work: w.label('Focus: 3 tasks left'), play: w.label('Enjoy the evening') }),
]);
