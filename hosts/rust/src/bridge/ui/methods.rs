// invoke(widget, method, ...args): the few widget methods that aren't properties, by GTK's names.
use gtk::prelude::*;

use super::super::Bridge;
use super::containers::unparent;
use crate::value::{Args, HostError, Value};

pub(super) fn invoke(
    b: &Bridge,
    widget: u32,
    method: &str,
    rest: &[Value],
) -> Result<Value, HostError> {
    let widget = b.widget(widget)?;
    let args = Args(rest.to_vec());
    let wrong = || HostError::invalid(format!("{} has no method '{method}'", widget.type_()));
    if let (Some(grid), "attach") = (widget.downcast_ref::<gtk::Grid>(), method) {
        attach(grid, &b.widget(args.u32(0)?)?, &args)?;
    } else if let Some(level) = widget.downcast_ref::<gtk::LevelBar>() {
        match method {
            "add_offset_value" => level.add_offset_value(&args.string(0)?, args.f64(1)?),
            "remove_offset_value" => level.remove_offset_value(Some(&args.string(0)?)),
            _ => return Err(wrong()),
        }
    } else if let (Some(stack), "add_named") = (widget.downcast_ref::<gtk::Stack>(), method) {
        let child = b.widget(args.u32(0)?)?;
        unparent(&child);
        stack.add_named(&child, Some(&args.string(1)?));
    } else {
        return Err(wrong());
    }
    Ok(Value::Null)
}

// `attach(child, column, row, width)`: a child already in the grid is moved rather than re-added.
fn attach(grid: &gtk::Grid, child: &gtk::Widget, args: &Args) -> Result<(), HostError> {
    let out_of_range = || HostError::invalid("grid: a cell out of range");
    let cell = |i: usize| args.i64(i).and_then(|n| i32::try_from(n).map_err(|_| out_of_range()));
    let (column, row, width) = (cell(1)?, cell(2)?, cell(3)?.max(1));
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
