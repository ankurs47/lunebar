// invoke(widget, method, ...args): the few widget methods that aren't properties, by GTK's names.
use gtk::glib;
use gtk::prelude::*;

use super::Bridge;
use super::containers::unparent;
use crate::engine::{Args, HostError, Value};

pub(super) fn invoke(b: &Bridge, args: &Args) -> Result<Value, HostError> {
    let widget = b.widget(args.u32(0)?)?;
    let method = args.string(1)?;
    let wrong = || HostError::invalid(format!("{} has no method '{method}'", widget.type_()));
    if let (Some(grid), "attach") = (widget.downcast_ref::<gtk::Grid>(), method.as_str()) {
        attach(grid, &b.widget(args.u32(2)?)?, args)?;
    } else if let Some(level) = widget.downcast_ref::<gtk::LevelBar>() {
        match method.as_str() {
            "add_offset_value" => level.add_offset_value(&args.string(2)?, args.f64(3)?),
            "remove_offset_value" => level.remove_offset_value(Some(&args.string(2)?)),
            _ => return Err(wrong()),
        }
    } else if let Some(calendar) = widget.downcast_ref::<gtk::Calendar>() {
        match method.as_str() {
            "set_date" => calendar.set_date(&parse_date(&args.string(2)?)?),
            "clear_marks" => calendar.clear_marks(),
            "mark_day" => calendar.mark_day(day_of_month(args)?),
            "day_is_marked" => return Ok(calendar.day_is_marked(day_of_month(args)?).into()),
            _ => return Err(wrong()),
        }
    } else if let (Some(stack), "add_named") =
        (widget.downcast_ref::<gtk::Stack>(), method.as_str())
    {
        let child = b.widget(args.u32(2)?)?;
        unparent(&child);
        stack.add_named(&child, Some(&args.string(3)?));
    } else {
        return Err(wrong());
    }
    Ok(Value::Null)
}

// `attach(child, column, row, width)`: a child already in the grid is moved rather than re-added.
fn attach(grid: &gtk::Grid, child: &gtk::Widget, args: &Args) -> Result<(), HostError> {
    let out_of_range = || HostError::invalid("grid: a cell out of range");
    let cell = |i: usize| args.i64(i).and_then(|n| i32::try_from(n).map_err(|_| out_of_range()));
    let (column, row, width) = (cell(3)?, cell(4)?, cell(5)?.max(1));
    if child.parent().as_ref() != Some(grid.upcast_ref()) {
        unparent(child);
        grid.attach(child, column, row, width, 1);
        return Ok(());
    }
    let layout = grid.layout_manager().ok_or_else(out_of_range)?.layout_child(child);
    let layout = layout.downcast::<gtk::GridLayoutChild>().map_err(|_| out_of_range())?;
    layout.set_column(column);
    layout.set_row(row);
    layout.set_column_span(width);
    Ok(())
}

fn day_of_month(args: &Args) -> Result<u32, HostError> {
    args.u32(2)
        .ok()
        .filter(|d| (1..=31).contains(d))
        .ok_or_else(|| HostError::invalid("not a day of the month"))
}

/// `'YYYY-MM-DD'` as local midnight on that day.
pub(super) fn parse_date(text: &str) -> Result<glib::DateTime, HostError> {
    let invalid = || HostError::invalid(format!("'{text}' isn't a date like '2026-12-05'"));
    let mut parts = text.splitn(3, '-').map(|p| p.parse::<i32>().map_err(|_| invalid()));
    let (Some(year), Some(month), Some(day)) = (parts.next(), parts.next(), parts.next()) else {
        return Err(invalid());
    };
    glib::DateTime::from_local(year?, month?, day?, 0, 0, 0.0).map_err(|_| invalid())
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::bridge::events::date_text;

    #[test]
    fn dates_round_trip() {
        let date = parse_date("2026-02-28").unwrap();
        assert_eq!(date_text(&date), "2026-02-28");
    }

    #[test]
    fn a_bad_date_is_an_error() {
        for text in ["2026-02-30", "2026-13-01", "today", "2026-02"] {
            assert!(parse_date(text).is_err(), "{text}");
        }
    }
}
