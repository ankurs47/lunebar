// Where a graph's values go in its box: the value range and the points, without GTK, so the
// geometry is tested on its own.

/// The values a graph spans, bottom to top, mapped onto a box `width` by `height`.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Plot {
    pub low: f64,
    pub high: f64,
    pub width: f32,
    pub height: f32,
}

impl Plot {
    /// The range `min`..`max`, each the data's own when not finite; a flat range is widened so the
    /// line sits in the middle. Bars stand on zero unless `min` is given. None without values.
    pub fn new(
        values: &[f64],
        min: f64,
        max: f64,
        from_zero: bool,
        size: (f32, f32),
    ) -> Option<Self> {
        if size.0 <= 0.0 || size.1 <= 0.0 {
            return None;
        }
        let finite = values.iter().copied().filter(|v| v.is_finite());
        let (data_low, data_high) = finite.fold(None, |range, v| match range {
            None => Some((v, v)),
            Some((lo, hi)) => Some((f64::min(lo, v), f64::max(hi, v))),
        })?;
        let data_low = if from_zero { data_low.min(0.0) } else { data_low };
        let mut low = if min.is_finite() { min } else { data_low };
        // A `min` above the data (or above `max`) leaves a flat range, never an inverted one.
        let mut high = if max.is_finite() { max } else { data_high }.max(low);
        if high - low <= f64::EPSILON {
            low -= 0.5;
            high += 0.5;
        }
        Some(Self { low, high, width: size.0, height: size.1 })
    }

    /// The height of `value`, from the top, clamped to the box.
    pub fn y(&self, value: f64) -> f32 {
        let share = ((value - self.low) / (self.high - self.low)).clamp(0.0, 1.0);
        (f64::from(self.height) * (1.0 - share)) as f32
    }

    /// Each value's point, spread evenly from the left edge to the right; one value spans the box.
    pub fn points(&self, values: &[f64]) -> Vec<(f32, f32)> {
        let values: Vec<f64> = values.iter().copied().filter(|v| v.is_finite()).collect();
        match values.as_slice() {
            [] => Vec::new(),
            [only] => vec![(0.0, self.y(*only)), (self.width, self.y(*only))],
            _ => {
                let step = self.width / (values.len() - 1) as f32;
                values.iter().enumerate().map(|(i, v)| (i as f32 * step, self.y(*v))).collect()
            }
        }
    }

    /// One bar per value as `(x, top, width, height)`, standing on zero (or the nearest edge).
    pub fn bars(&self, values: &[f64]) -> Vec<(f32, f32, f32, f32)> {
        let values: Vec<f64> = values.iter().copied().filter(|v| v.is_finite()).collect();
        if values.is_empty() {
            return Vec::new();
        }
        let slot = self.width / values.len() as f32;
        let gap = if slot > 3.0 { 1.0 } else { 0.0 };
        let base = self.y(0.0);
        let bar = |(i, v): (usize, &f64)| {
            let (top, bottom) = (self.y(*v).min(base), self.y(*v).max(base));
            (i as f32 * slot, top, slot - gap, bottom - top)
        };
        values.iter().enumerate().map(bar).collect()
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const AUTO: f64 = f64::NAN;

    #[test]
    fn the_range_is_the_data_unless_given() {
        let plot = Plot::new(&[2.0, 6.0, 4.0], AUTO, AUTO, false, (10.0, 10.0)).unwrap();
        assert_eq!((plot.low, plot.high), (2.0, 6.0));
        let plot = Plot::new(&[2.0, 6.0], 0.0, 100.0, false, (10.0, 10.0)).unwrap();
        assert_eq!((plot.low, plot.high), (0.0, 100.0));
    }

    #[test]
    fn bars_stand_on_zero_and_a_flat_range_is_widened() {
        let plot = Plot::new(&[2.0, 6.0], AUTO, AUTO, true, (10.0, 10.0)).unwrap();
        assert_eq!((plot.low, plot.high), (0.0, 6.0));
        let plot = Plot::new(&[5.0, 5.0], AUTO, AUTO, false, (10.0, 10.0)).unwrap();
        assert_eq!((plot.low, plot.high), (4.5, 5.5));
    }

    #[test]
    fn a_min_above_the_data_or_max_never_inverts_the_range() {
        let plot = Plot::new(&[2.0, 6.0], 10.0, AUTO, false, (10.0, 10.0)).unwrap();
        assert_eq!((plot.low, plot.high), (9.5, 10.5));
        let plot = Plot::new(&[2.0], 10.0, 5.0, false, (10.0, 10.0)).unwrap();
        assert!(plot.high > plot.low);
    }

    #[test]
    fn an_empty_box_has_no_plot() {
        assert_eq!(Plot::new(&[1.0], AUTO, AUTO, false, (0.0, 10.0)), None);
    }

    #[test]
    fn no_values_no_plot() {
        assert_eq!(Plot::new(&[], AUTO, AUTO, false, (10.0, 10.0)), None);
        assert_eq!(Plot::new(&[f64::NAN], AUTO, AUTO, false, (10.0, 10.0)), None);
    }

    #[test]
    fn points_spread_across_the_width_and_clamp_to_the_box() {
        let plot = Plot::new(&[0.0], 0.0, 10.0, false, (20.0, 10.0)).unwrap();
        assert_eq!(plot.points(&[0.0, 5.0, 20.0]), vec![(0.0, 10.0), (10.0, 5.0), (20.0, 0.0)]);
        assert_eq!(plot.points(&[5.0]), vec![(0.0, 5.0), (20.0, 5.0)]);
    }

    #[test]
    fn bars_fill_slots_with_a_gap() {
        let plot = Plot::new(&[0.0], 0.0, 10.0, true, (20.0, 10.0)).unwrap();
        assert_eq!(plot.bars(&[5.0, 10.0]), vec![(0.0, 5.0, 9.0, 5.0), (10.0, 0.0, 9.0, 10.0)]);
        let negative = Plot::new(&[0.0], -10.0, 10.0, true, (4.0, 10.0)).unwrap();
        assert_eq!(negative.bars(&[-10.0]), vec![(0.0, 5.0, 3.0, 5.0)]);
    }
}
