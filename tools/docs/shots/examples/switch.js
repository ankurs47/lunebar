// shot: panel
import { state, w } from 'lunebar';

export default w.column([
    w.item({ title: 'Wi-Fi', trailing: w.switch(state(true)) }),
    w.item({ title: 'Bluetooth', trailing: w.switch(state(false)) }),
]);
