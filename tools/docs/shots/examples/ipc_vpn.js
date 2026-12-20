// shot: none
import { exec, ipc, state } from 'lunebar';

// `lunebar msg call vpn` runs this and prints the answer.
const vpn = state(false);
ipc.on('vpn', async () => {
    await exec(['nmcli', 'connection', vpn.peek() ? 'down' : 'up', 'work']);
    vpn.set(!vpn.peek());
    return vpn.peek() ? 'on' : 'off';
});
