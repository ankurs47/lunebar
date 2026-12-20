// shot: panel
import { state, w } from 'lunebar';

export default w.panel({
    title: 'Sound',
    body: [
        w.level(state(55), { icon: 'audio-volume-medium-symbolic', name: 'Speakers' }),
        w.level(state(30), { icon: 'audio-headphones-symbolic', name: 'Headphones' }),
    ],
});
