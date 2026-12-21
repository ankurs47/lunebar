// The bars `lunebar msg bar hide` hid (ipc.md, "Visibility"), by placement key. They stay hidden
// across reloads and while their output is unplugged, until `show`; `hide_on_fullscreen` hides a
// bar besides, on its own.
use std::collections::HashSet;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(super) enum Action {
    Show,
    Hide,
    /// Hides the bars if any of them shows, else shows them.
    Toggle,
}

impl Action {
    pub(super) fn parse(word: Option<&str>) -> Result<Self, String> {
        match word {
            Some("show") => Ok(Self::Show),
            Some("hide") => Ok(Self::Hide),
            Some("toggle") => Ok(Self::Toggle),
            _ => Err("bar: show, hide or toggle".to_owned()),
        }
    }
}

/// A bar window as `msg bar` picks it: `main@DP-1`, `main`, `DP-1`.
pub(super) struct Bar<'a> {
    pub key: &'a str,
    pub name: &'a str,
    pub output: &'a str,
}

#[derive(Default)]
pub(super) struct Hides(HashSet<String>);

impl Hides {
    pub(super) fn contains(&self, key: &str) -> bool {
        self.0.contains(key)
    }

    /// Applies `action` to the bars named `name` on `output`; every one for `None`.
    pub(super) fn apply(
        &mut self,
        action: Action,
        bars: &[Bar],
        name: Option<&str>,
        output: Option<&str>,
    ) -> Result<(), String> {
        let keys = targets(bars, name, output)?;
        let hide = match action {
            Action::Show => false,
            Action::Hide => true,
            Action::Toggle => keys.iter().any(|k| !self.0.contains(*k)),
        };
        for key in keys {
            if hide {
                self.0.insert(key.to_owned())
            } else {
                self.0.remove(key)
            };
        }
        Ok(())
    }
}

// The keys of the bars named `name` on `output`, or why there are none.
fn targets<'a>(
    bars: &[Bar<'a>],
    name: Option<&str>,
    output: Option<&str>,
) -> Result<Vec<&'a str>, String> {
    let named: Vec<&Bar> = bars.iter().filter(|b| name.is_none_or(|n| b.name == n)).collect();
    if let Some(name) = name.filter(|_| named.is_empty()) {
        let mut names: Vec<&str> = bars.iter().map(|b| b.name).collect();
        names.sort_unstable();
        names.dedup();
        let names = if names.is_empty() { "none".to_owned() } else { names.join(", ") };
        return Err(format!("no bar named '{name}'; bars: {names}"));
    }
    let keys: Vec<&str> =
        named.iter().filter(|b| output.is_none_or(|o| b.output == o)).map(|b| b.key).collect();
    if let Some(output) = output.filter(|_| keys.is_empty()) {
        let which = name.map_or("no bar".to_owned(), |n| format!("bar '{n}' isn't"));
        return Err(format!("{which} on output '{output}'"));
    }
    Ok(keys)
}

#[cfg(test)]
mod tests {
    use super::*;

    const BARS: [Bar; 3] = [
        Bar { key: "main@A", name: "main", output: "A" },
        Bar { key: "main@B", name: "main", output: "B" },
        Bar { key: "side@A", name: "side", output: "A" },
    ];

    fn hidden(hides: &Hides) -> Vec<&str> {
        BARS.iter().map(|b| b.key).filter(|k| hides.contains(k)).collect()
    }

    #[test]
    fn a_bar_and_an_output_narrow_every_bar() {
        let mut hides = Hides::default();
        hides.apply(Action::Hide, &BARS, Some("main"), None).unwrap();
        assert_eq!(hidden(&hides), ["main@A", "main@B"]);
        hides.apply(Action::Show, &BARS, None, Some("B")).unwrap();
        assert_eq!(hidden(&hides), ["main@A"]);
        hides.apply(Action::Hide, &BARS, None, None).unwrap();
        assert_eq!(hidden(&hides).len(), 3);
    }

    #[test]
    fn toggle_hides_all_while_any_shows() {
        let mut hides = Hides::default();
        hides.apply(Action::Hide, &BARS, Some("side"), None).unwrap();
        hides.apply(Action::Toggle, &BARS, None, Some("A")).unwrap();
        assert_eq!(hidden(&hides), ["main@A", "side@A"]);
        hides.apply(Action::Toggle, &BARS, None, Some("A")).unwrap();
        assert!(hidden(&hides).is_empty());
    }

    #[test]
    fn unknown_bars_and_outputs_are_errors() {
        let mut hides = Hides::default();
        let error = |name, output| Hides::default().apply(Action::Hide, &BARS, name, output);
        assert_eq!(error(Some("top"), None), Err("no bar named 'top'; bars: main, side".into()));
        assert_eq!(error(None, Some("C")), Err("no bar on output 'C'".into()));
        assert_eq!(error(Some("side"), Some("B")), Err("bar 'side' isn't on output 'B'".into()));
        assert_eq!(hides.apply(Action::Hide, &[], None, None), Ok(()));
        assert_eq!(Action::parse(Some("flip")), Err("bar: show, hide or toggle".into()));
    }
}
