// A dropdown's looks under base.css, opened by the script (`lunebar msg open menu`): the parts the
// built-ins' dropdowns share, with fixed values.
import { icon, state, w } from 'lunebar';

const content = () =>
    w.column([
        w.header('Dropdown', { subtitle: 'Screenshot test', icon: icon.wifi(70), pill: 'on' }),
        w.section('Section', [
            w.facts([['Fact', 'value']]),
            w.item({ icon: icon.wifi(40), title: 'Item', subtitle: 'subtitle' }),
            w.level(state(40), { icon: icon.volume(40), name: 'Level' }),
        ]),
        w.choices(state('b'), ['a', 'b', 'c']),
        w.row([w.label('Switch', { hexpand: true }), w.switch(state(true))]),
    ]);

export default {
    bars: {
        main: {
            left: [w.button('Menu', { name: 'menu', dropdown: content })],
        },
    },
};
