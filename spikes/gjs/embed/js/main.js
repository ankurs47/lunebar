// The built-in entry point, also inside the binary; it would load the user's ~/.config/lunebar config.
import Lunebar from 'gi://Lunebar';
import {clock} from './widgets/clock.js';

const bar = Lunebar.Bar.get_default();
bar.box.append(clock({format: '%a %d %b  %H:%M'}));
print(`main.js (resource) running against Lunebar ${bar.version}; module URL ${import.meta.url}`);
