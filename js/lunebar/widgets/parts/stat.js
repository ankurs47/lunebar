// `w.stat` (widgets.md, "Parts"): a caption and value over a subtitle, a level bar and a chart.
import { number, numbers, one_of, text } from '../../checks.js';
import { column, row } from '../box.js';
import { define_widget } from '../define.js';
import { graph } from '../graph.js';
import { marks_check, progress as progress_bar } from '../progress.js';
import { text_label } from './text.js';

/** `w.stat(caption, value, { subtitle, progress, max, marks, chart, chart_kind })`. */
export const stat = define_widget('stat', {
    content: [text, text],
    options: {
        subtitle: text,
        progress: number,
        max: number,
        marks: marks_check,
        chart: numbers,
        chart_kind: one_of('line', 'area', 'bars'),
    },
    render([caption, value], { subtitle, progress, max, marks, chart, chart_kind }) {
        return column([
            row([text_label(caption, 'caption', { hexpand: true }), text_label(value, 'value')]),
            text_label(subtitle, 'subtitle'),
            progress !== undefined && progress_bar(progress, { max, marks }),
            chart !== undefined && graph(chart, { kind: chart_kind }),
        ]);
    },
});
