use log::Level;

use super::{DOMAIN_PREFIX, level_named};

/// Which messages are shown: Lunebar's at their source's level or above (`threshold` for a source
/// with none of its own), and libraries' info and debug messages only for the domains named in
/// `G_MESSAGES_DEBUG`.
#[derive(Clone, Debug)]
pub struct Filter {
    threshold: Level,
    sources: Vec<(String, Level)>,
    debug_domains: Vec<String>,
}

impl Filter {
    pub fn new(threshold: Level, messages_debug: Option<&str>) -> Self {
        let domains =
            messages_debug.unwrap_or_default().split([',', ' ']).filter(|d| !d.is_empty());
        Self { threshold, sources: Vec::new(), debug_domains: domains.map(str::to_owned).collect() }
    }

    /// A filter from a `--log-level` spec: a level, sources' levels (`network=debug`), or both,
    /// comma-separated (diagnostics.md, "The log").
    pub fn from_spec(spec: &str, messages_debug: Option<&str>) -> Result<Self, String> {
        let mut filter = Self::new(Level::Info, messages_debug);
        if spec.trim().is_empty() {
            return Err("an empty log level: give debug, info, warn or error".into());
        }
        for part in spec.split(',').map(str::trim) {
            let (source, name) = match part.split_once('=') {
                Some((source, name)) => (Some(source.trim()), name.trim()),
                None => (None, part),
            };
            let level = level_named(name)
                .ok_or_else(|| format!("'{name}' isn't a log level: debug, info, warn or error"))?;
            match source {
                Some("") => return Err(format!("'{part}': a source before the '='")),
                Some(source) => filter.sources.push((source.to_owned(), level)),
                None => filter.threshold = level,
            }
        }
        Ok(filter)
    }

    pub fn shows(&self, level: Level, domain: Option<&str>) -> bool {
        match domain.and_then(|d| d.strip_prefix(DOMAIN_PREFIX)) {
            Some(source) => self.shows_source(level, source),
            // A library's info and debug messages (GTK's Vulkan loader chatter) only on request,
            // as GLib's own writer does.
            None if level >= Level::Info => self.debugged(domain),
            None => level <= self.threshold,
        }
    }

    /// `shows` for one of Lunebar's sources.
    pub fn shows_source(&self, level: Level, source: &str) -> bool {
        let wanted = self.sources.iter().rev().find(|(s, _)| s == source).map(|(_, l)| *l);
        level <= wanted.unwrap_or(self.threshold)
    }

    fn debugged(&self, domain: Option<&str>) -> bool {
        self.debug_domains.iter().any(|d| d == "all" || Some(d.as_str()) == domain)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn lunebar_messages_follow_the_threshold() {
        let f = Filter::new(Level::Warn, None);
        assert!(!f.shows(Level::Info, Some("Lunebar-core")));
        assert!(f.shows(Level::Error, Some("Lunebar-core")));
    }

    #[test]
    fn library_info_and_debug_need_g_messages_debug() {
        let f = Filter::new(Level::Debug, Some("Gtk, Gdk"));
        assert!(f.shows(Level::Debug, Some("Gtk")));
        assert!(!f.shows(Level::Debug, Some("GLib")));
        assert!(!Filter::new(Level::Info, None).shows(Level::Info, Some("Gdk")));
        assert!(Filter::new(Level::Info, None).shows(Level::Warn, Some("Gdk")));
        assert!(f.shows(Level::Debug, Some("Lunebar-core")));
        assert!(Filter::new(Level::Info, Some("all")).shows(Level::Debug, Some("GLib")));
    }

    #[test]
    fn a_spec_sets_the_threshold_and_sources_levels() {
        let f = Filter::from_spec("warn, network=debug", None).unwrap();
        assert!(f.shows_source(Level::Debug, "network"));
        assert!(!f.shows_source(Level::Info, "core"));
        assert!(f.shows(Level::Debug, Some("Lunebar-network")));
        assert!(!f.shows(Level::Info, Some("Lunebar-audio")));
        let f = Filter::from_spec("debug", None).unwrap();
        assert!(f.shows_source(Level::Debug, "core"));
    }

    #[test]
    fn a_bad_spec_says_why() {
        assert!(Filter::from_spec("loud", None).unwrap_err().contains("isn't a log level"));
        assert!(Filter::from_spec("=debug", None).is_err());
        assert!(Filter::from_spec("", None).is_err());
        assert!(Filter::from_spec(" ", None).is_err());
        assert!(Filter::from_spec(",", None).is_err());
        assert!(Filter::from_spec("warn,", None).is_err(), "a stray comma is an error");
        assert!(Filter::from_spec("warn,,network=debug", None).is_err());
        assert!(Filter::from_spec(" , ", None).is_err());
    }
}
