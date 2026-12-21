// `w.stat` (widgets.md, "Parts"): a caption and its figure on one line, a secondary figure and a
// note under it, a level bar and a chart only when given; `compact` stacks it vertically as a
// tile for a row of tiles.
import { boolean, number, numbers, one_of, text } from '../../validate/checks.js';
import { column, row } from '../primitives/box.js';
import { graph } from '../primitives/graph.js';
import { marks_check, progress as progress_bar } from '../primitives/progress.js';
import { define_widget } from '../runtime/define.js';
import { text_label } from './text.js';

/**
 * `w.stat(caption, value, { detail, note, progress, max, marks, chart, chart_kind, compact })`.
 */
export const stat = define_widget('stat', {
    content: [text, text],
    options: {
        detail: text,
        note: text,
        progress: number,
        max: number,
        marks: marks_check,
        chart: numbers,
        chart_kind: one_of('line', 'area', 'bars'),
        compact: boolean,
    },
    fixed: ['compact'],
    render(
        [caption, value],
        { detail, note, progress, max, marks, chart, chart_kind, compact = false },
    ) {
        const figure = text_label(value, 'figure');
        const caption_label = text_label(caption, 'caption', { hexpand: true });
        const line = compact
            ? column([figure, caption_label], { class: 'line' })
            : row([caption_label, figure], { class: 'line' });
        return column(
            [
                line,
                text_label(detail, 'detail'),
                text_label(note, 'note'),
                progress !== undefined && progress_bar(progress, { max, marks }),
                chart !== undefined && graph(chart, { kind: chart_kind }),
            ],
            { class: { compact } },
        );
    },
});
