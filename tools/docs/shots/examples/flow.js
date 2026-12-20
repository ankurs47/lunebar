// shot: panel
import { w } from 'lunebar';

export default w.flow(
    ['rust', 'gtk4', 'wayland', 'javascript', 'quickjs', 'sway', 'hyprland', 'niri'].map((t) =>
        w.chip(t),
    ),
    { max_per_line: 4, spacing: 6 },
);
