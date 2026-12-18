// Where the app's runtimes are (architecture.md, "Reload and errors"): none while the compositor
// starts, then the active one, then the active one and the pending one a reload is trying. The
// transitions are here, with no GTK, so what may follow what is tested on its own.

/// The runtimes `R` and how they relate.
#[derive(Debug, Default, PartialEq, Eq)]
pub(super) enum ReloadState<R> {
    /// The compositor is starting; the first runtime starts when it's done.
    #[default]
    Starting,
    Running {
        active: R,
    },
    /// `pending` loads the config again; `active` stays until it has loaded.
    Reloading {
        active: R,
        pending: R,
    },
}

impl<R: Clone> ReloadState<R> {
    pub(super) fn active(&self) -> Option<&R> {
        match self {
            Self::Starting => None,
            Self::Running { active } | Self::Reloading { active, .. } => Some(active),
        }
    }

    pub(super) fn pending(&self) -> Option<&R> {
        match self {
            Self::Reloading { pending, .. } => Some(pending),
            Self::Starting | Self::Running { .. } => None,
        }
    }

    pub(super) fn is_reloading(&self) -> bool {
        self.pending().is_some()
    }

    /// The first runtime starts, as the compositor is up. Not from any other state: the runtime
    /// there is is kept, and `runtime` is handed back.
    pub(super) fn start(&mut self, runtime: R) -> Result<(), R> {
        match self {
            Self::Starting => {
                *self = Self::Running { active: runtime };
                Ok(())
            }
            Self::Running { .. } | Self::Reloading { .. } => Err(runtime),
        }
    }

    /// A reload's runtime starts. Hands back the one it replaces, if a reload was already running,
    /// to be shut down; before the compositor is up there is no reload to run, and `pending` comes
    /// back as the error.
    pub(super) fn reload(&mut self, pending: R) -> Result<Option<R>, R> {
        match self {
            Self::Starting => Err(pending),
            Self::Running { active } => {
                *self = Self::Reloading { active: active.clone(), pending };
                Ok(None)
            }
            Self::Reloading { pending: stale, .. } => Ok(Some(std::mem::replace(stale, pending))),
        }
    }

    /// The pending runtime loaded: it's the active one now. Returns `(new, old)`.
    pub(super) fn accept(&mut self) -> Option<(R, R)> {
        let Self::Reloading { active, pending } = self else { return None };
        let (new, old) = (pending.clone(), active.clone());
        *self = Self::Running { active: new.clone() };
        Some((new, old))
    }

    /// The pending runtime failed: the active one stays. Returns the failed one.
    pub(super) fn reject(&mut self) -> Option<R> {
        let Self::Reloading { active, pending } = self else { return None };
        let (failed, active) = (pending.clone(), active.clone());
        *self = Self::Running { active };
        Some(failed)
    }

    /// Every runtime, pending first, leaving none: the app is quitting.
    pub(super) fn take_all(&mut self) -> Vec<R> {
        match std::mem::take(self) {
            Self::Starting => Vec::new(),
            Self::Running { active } => vec![active],
            Self::Reloading { active, pending } => vec![pending, active],
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn running() -> ReloadState<u32> {
        let mut state = ReloadState::default();
        state.start(1).unwrap();
        state
    }

    #[test]
    fn nothing_reloads_before_the_first_runtime_starts() {
        let mut state = ReloadState::default();
        assert_eq!(state.reload(2), Err(2));
        assert_eq!((state.active(), state.pending()), (None, None));
        assert_eq!(state.accept(), None);
        assert_eq!(state.reject(), None);
    }

    #[test]
    fn only_the_first_runtime_starts_from_starting() {
        let mut state = running();
        assert_eq!(state.start(2), Err(2));
        assert_eq!(state.active(), Some(&1));
    }

    #[test]
    fn an_accepted_reload_replaces_the_active_runtime() {
        let mut state = running();
        assert_eq!(state.reload(2), Ok(None));
        assert_eq!((state.active(), state.pending()), (Some(&1), Some(&2)));
        assert_eq!(state.accept(), Some((2, 1)));
        assert_eq!((state.active(), state.pending()), (Some(&2), None));
    }

    #[test]
    fn a_rejected_reload_keeps_the_active_runtime() {
        let mut state = running();
        state.reload(2).unwrap();
        assert_eq!(state.reject(), Some(2));
        assert_eq!((state.active(), state.is_reloading()), (Some(&1), false));
    }

    #[test]
    fn a_second_reload_replaces_the_first_pending_runtime() {
        let mut state = running();
        state.reload(2).unwrap();
        assert_eq!(state.reload(3), Ok(Some(2)));
        assert_eq!(state.pending(), Some(&3));
    }

    #[test]
    fn quitting_takes_every_runtime_pending_first() {
        let mut state = running();
        state.reload(2).unwrap();
        assert_eq!(state.take_all(), [2, 1]);
        assert_eq!(state, ReloadState::Starting);
        assert!(state.take_all().is_empty());
    }
}
