// Which player the bar shows: the one that started playing last; while it plays or nothing else
// does, it stays, even paused; when it goes, a playing one, else the first.
use std::collections::BTreeSet;

use super::Player;

#[derive(Debug, Default)]
pub struct Current {
    chosen: Option<String>,
    playing: BTreeSet<String>,
}

impl Current {
    /// The id of the current player among `players` (in their order) after this change.
    pub fn pick(&mut self, players: &[Player]) -> Option<String> {
        let playing: BTreeSet<String> =
            players.iter().filter(|p| p.status == "playing").map(|p| p.id.clone()).collect();
        // Of several that started at once, the first, as when none stays.
        let started =
            players.iter().find(|p| playing.contains(&p.id) && !self.playing.contains(&p.id));
        if let Some(player) = started {
            self.chosen = Some(player.id.clone());
        } else if !self.keeps(players, &playing) {
            let first = players.iter().find(|p| playing.contains(&p.id)).or(players.first());
            self.chosen = first.map(|p| p.id.clone());
        }
        self.playing = playing;
        self.chosen.clone()
    }

    // The chosen player stays while it's there, and plays or nothing else does.
    fn keeps(&self, players: &[Player], playing: &BTreeSet<String>) -> bool {
        let Some(id) = &self.chosen else { return false };
        players.iter().any(|p| &p.id == id) && (playing.contains(id) || playing.is_empty())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn player(id: &str, status: &'static str) -> Player {
        Player { id: id.into(), status, ..Player::default() }
    }

    #[test]
    fn the_last_to_start_playing_is_current_and_stays_while_paused() {
        let mut current = Current::default();
        let both = |a, b| [player("a", a), player("b", b)];
        assert_eq!(current.pick(&both("paused", "paused")).as_deref(), Some("a"));
        assert_eq!(current.pick(&both("paused", "playing")).as_deref(), Some("b"));
        assert_eq!(current.pick(&both("playing", "playing")).as_deref(), Some("a"), "started last");
        assert_eq!(current.pick(&both("paused", "playing")).as_deref(), Some("b"), "a stopped");
        assert_eq!(current.pick(&both("paused", "paused")).as_deref(), Some("b"), "kept");
    }

    #[test]
    fn a_player_that_goes_hands_over_to_one_playing_else_the_first() {
        let mut current = Current::default();
        let list = [player("a", "paused"), player("b", "playing"), player("c", "paused")];
        assert_eq!(current.pick(&list).as_deref(), Some("b"));
        assert_eq!(
            current.pick(&[player("a", "paused"), player("c", "paused")]).as_deref(),
            Some("a")
        );
        assert_eq!(current.pick(&[]), None);
    }
}
