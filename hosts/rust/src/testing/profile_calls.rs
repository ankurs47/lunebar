// A fake for `network::profiles::ProfileCalls`: it records what was deleted, and refuses the
// deletes it was told to.
use std::cell::RefCell;

use crate::network::profiles::{NewSettings, ProfileCalls};

#[derive(Default)]
pub struct FakeProfiles {
    refuses: Vec<String>,
    deleted: RefCell<Vec<String>>,
}

impl FakeProfiles {
    pub fn failing_to_delete<const N: usize>(profiles: [&str; N]) -> Self {
        Self { refuses: profiles.map(String::from).to_vec(), ..Self::default() }
    }

    /// The profiles deleted so far, in order.
    pub fn deleted(&self) -> Vec<String> {
        self.deleted.borrow().clone()
    }
}

impl ProfileCalls for FakeProfiles {
    async fn add_and_activate(&self, _: NewSettings) -> Result<(String, String), String> {
        Ok(("/profile/new".into(), "/active/new".into()))
    }

    async fn activate(&self, _: &str) -> Result<String, String> {
        Ok("/active/saved".into())
    }

    async fn delete(&self, profile: &str) -> Result<(), String> {
        if self.refuses.iter().any(|p| p == profile) {
            return Err("refused".into());
        }
        self.deleted.borrow_mut().push(profile.to_owned());
        Ok(())
    }
}
