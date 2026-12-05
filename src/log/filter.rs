use log::Level;

use super::DOMAIN_PREFIX;

/// Which messages are shown: all at `threshold` or above, except libraries' info and debug
/// messages, shown only for the domains named in `G_MESSAGES_DEBUG`.
#[derive(Clone, Debug)]
pub struct Filter {
    threshold: Level,
    debug_domains: Vec<String>,
}

impl Filter {
    pub fn new(threshold: Level, messages_debug: Option<&str>) -> Self {
        let domains =
            messages_debug.unwrap_or_default().split([',', ' ']).filter(|d| !d.is_empty());
        Self { threshold, debug_domains: domains.map(str::to_owned).collect() }
    }

    pub fn shows(&self, level: Level, domain: Option<&str>) -> bool {
        let lunebar = domain.is_some_and(|d| d.starts_with(DOMAIN_PREFIX));
        // A library's info and debug messages (GTK's Vulkan loader chatter) only on request, as
        // GLib's own writer does.
        if level >= Level::Info && !lunebar {
            return self.debugged(domain);
        }
        level <= self.threshold
    }

    /// `shows` for one of Lunebar's sources; per-source levels come with --log-level (#32).
    pub fn shows_source(&self, level: Level, _source: &str) -> bool {
        level <= self.threshold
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
}
