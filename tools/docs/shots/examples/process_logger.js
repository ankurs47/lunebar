// shot: none
import { process } from 'lunebar';

const logger = process(['journalctl', '-f', '-o', 'cat'], {
    on_message: (line) => console.log(line),
    restart: true,
});
logger.write('...'); // to its stdin
