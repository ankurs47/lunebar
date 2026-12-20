// shot: panel
import { w } from 'lunebar';

export default w.scroll(
    w.column(
        ['Alpha', 'Bravo', 'Charlie', 'Delta', 'Echo', 'Foxtrot', 'Golf', 'Hotel'].map((n) =>
            w.item({ title: n }),
        ),
    ),
    { max_height: 160 },
);
