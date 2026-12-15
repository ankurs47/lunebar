// What joining and forgetting a Wi-Fi network ask of a connection manager's profiles, apart from
// the D-Bus it goes over, so a fake stands in for it in tests (testing/profile_calls.rs).
use std::collections::HashMap;
use std::future::Future;

/// A new profile's settings, as `convert::new_wifi` builds them.
pub(crate) type NewSettings = HashMap<String, HashMap<String, gtk::glib::Variant>>;

pub(crate) trait ProfileCalls {
    /// Adds a profile from `settings` and starts it: its path and the active connection's.
    async fn add_and_activate(&self, settings: NewSettings) -> Result<(String, String), String>;
    /// Starts the saved profile at `profile`: the active connection's path.
    async fn activate(&self, profile: &str) -> Result<String, String>;
    async fn delete(&self, profile: &str) -> Result<(), String>;
}

/// What a join starts.
pub(crate) enum Target {
    Saved(String),
    New(NewSettings),
}

/// Starts `target` and resolves as `wait` does for the active connection's path.
pub(crate) async fn join<C, F>(
    calls: &C,
    target: Target,
    wait: impl FnOnce(String) -> F,
) -> Result<(), String>
where
    C: ProfileCalls,
    F: Future<Output = Result<(), String>>,
{
    match target {
        Target::Saved(profile) => wait(calls.activate(&profile).await?).await,
        Target::New(settings) => {
            let (profile, active) = calls.add_and_activate(settings).await?;
            let result = wait(active).await;
            if result.is_err() {
                discard(calls, &profile).await;
            }
            result
        }
    }
}

// A profile a failed join added is saved, and would read as a known network: a retry would
// activate it without asking for a password again. It may already be gone.
async fn discard<C: ProfileCalls>(calls: &C, profile: &str) {
    if let Err(e) = calls.delete(profile).await {
        log::debug!(target: "network", "can't delete the profile of a failed join: {e}");
    }
}

/// Deletes each of `profiles`, going on past one that can't be deleted.
pub(crate) async fn delete_all<C: ProfileCalls>(
    calls: &C,
    profiles: &[String],
) -> Result<(), String> {
    let mut failures = Vec::new();
    for profile in profiles {
        if let Err(e) = calls.delete(profile).await {
            failures.push(e);
        }
    }
    match failures.first() {
        None => Ok(()),
        Some(first) => {
            Err(format!("{} of {} profiles stayed: {first}", failures.len(), profiles.len()))
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::testing::profile_calls::FakeProfiles;

    fn block_on<T>(future: impl Future<Output = T>) -> T {
        gtk::glib::MainContext::new().block_on(future)
    }

    fn new_target() -> Target {
        Target::New(NewSettings::new())
    }

    #[test]
    fn a_new_profile_whose_activation_fails_is_deleted() {
        let calls = FakeProfiles::default();
        let result = block_on(join(&calls, new_target(), |_| async { Err("bad password".into()) }));
        assert_eq!(result, Err("bad password".to_owned()));
        assert_eq!(calls.deleted(), ["/profile/new"]);
    }

    #[test]
    fn a_new_profile_that_connects_is_kept() {
        let calls = FakeProfiles::default();
        assert_eq!(block_on(join(&calls, new_target(), |_| async { Ok(()) })), Ok(()));
        assert!(calls.deleted().is_empty());
    }

    #[test]
    fn a_saved_profile_whose_activation_fails_is_kept() {
        let calls = FakeProfiles::default();
        let target = Target::Saved("/profile/saved".into());
        let result = block_on(join(&calls, target, |_| async { Err("out of range".into()) }));
        assert_eq!(result, Err("out of range".to_owned()));
        assert!(calls.deleted().is_empty());
    }

    #[test]
    fn the_wait_gets_the_active_connection() {
        let calls = FakeProfiles::default();
        let seen = std::cell::RefCell::new(String::new());
        let wait = |active: String| {
            *seen.borrow_mut() = active;
            async { Ok(()) }
        };
        block_on(join(&calls, new_target(), wait)).unwrap();
        assert_eq!(*seen.borrow(), "/active/new");
    }

    #[test]
    fn forgetting_deletes_every_profile_even_after_one_fails() {
        let calls = FakeProfiles::failing_to_delete(["/profile/b"]);
        let profiles = ["/profile/a", "/profile/b", "/profile/c"].map(String::from);
        let result = block_on(delete_all(&calls, &profiles));
        assert_eq!(calls.deleted(), ["/profile/a", "/profile/c"]);
        assert!(result.is_err_and(|e| e.contains("1 of 3")));
    }

    #[test]
    fn forgetting_every_profile_is_ok() {
        let calls = FakeProfiles::default();
        let profiles = ["/profile/a", "/profile/b"].map(String::from);
        assert_eq!(block_on(delete_all(&calls, &profiles)), Ok(()));
        assert_eq!(calls.deleted(), ["/profile/a", "/profile/b"]);
    }
}
