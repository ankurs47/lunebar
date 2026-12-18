// Hyprland's event stream (`.socket2.sock`): one `name>>data` line per event. A few events carry
// all they change and apply in place; the rest only say the snapshot is stale.
use super::messages::{id, submap_name};

#[derive(Clone, Debug, PartialEq)]
pub enum Event {
    Title {
        id: String,
        title: String,
    },
    /// `None` when no window has focus.
    Focus(Option<String>),
    Urgent(String),
    Closed(String),
    Submap(Option<String>),
    /// Something the snapshot holds changed: fetch it again.
    Stale,
}

// Events whose change only a new snapshot shows. The v1 twins of these are left out: Hyprland
// sends both. `monitorremoved` stays for Hyprland before `monitorremovedv2`; a batch of events
// refetches once however many say so.
const STALE: [&str; 16] = [
    "monitorremoved",
    "openwindow",
    "movewindowv2",
    "changefloatingmode",
    "fullscreen",
    "workspacev2",
    "focusedmonv2",
    "createworkspacev2",
    "destroyworkspacev2",
    "moveworkspacev2",
    "renameworkspace",
    "activespecialv2",
    "monitoraddedv2",
    "monitorremovedv2",
    "activelayout",
    "configreloaded",
];

/// The event `line` is, or `None` for one Lunebar doesn't read.
pub fn parse(line: &str) -> Option<Event> {
    let (name, data) = line.split_once(">>")?;
    Some(match name {
        "windowtitlev2" => {
            let (address, title) = data.split_once(',')?;
            Event::Title { id: id(address).to_owned(), title: title.to_owned() }
        }
        "activewindowv2" => Event::Focus((!data.is_empty()).then(|| id(data).to_owned())),
        "urgent" => Event::Urgent(id(data).to_owned()),
        "closewindow" => Event::Closed(id(data).to_owned()),
        "submap" => Event::Submap(submap_name(data.to_owned())),
        n if STALE.contains(&n) => Event::Stale,
        _ => return None,
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn in_place_events_carry_their_change() {
        let title = parse("windowtitlev2>>5653edaa7970,a, b").expect("an event");
        assert_eq!(title, Event::Title { id: "5653edaa7970".into(), title: "a, b".into() });
        assert_eq!(parse("activewindowv2>>"), Some(Event::Focus(None)));
        assert_eq!(parse("activewindowv2>>5653"), Some(Event::Focus(Some("5653".into()))));
        assert_eq!(parse("urgent>>5653"), Some(Event::Urgent("5653".into())));
        assert_eq!(parse("closewindow>>5653"), Some(Event::Closed("5653".into())));
        assert_eq!(parse("submap>>resize"), Some(Event::Submap(Some("resize".into()))));
        assert_eq!(parse("submap>>"), Some(Event::Submap(None)));
    }

    #[test]
    fn structural_events_are_stale_and_the_rest_skipped() {
        assert_eq!(parse("openwindow>>5653,1,foot,foot"), Some(Event::Stale));
        assert_eq!(parse("workspacev2>>2,2"), Some(Event::Stale));
        assert_eq!(parse("workspace>>2"), None);
        assert_eq!(parse("activewindow>>foot,foot"), None);
        assert_eq!(parse("not an event"), None);
        assert_eq!(parse("windowtitlev2>>no-comma"), None);
    }
}
