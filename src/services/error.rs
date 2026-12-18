// How a service's failures reach JS (architecture.md, "Calls that end with their owner"): built on
// the engine's `HostError`, which knows nothing of services.
use crate::engine::HostError;

/// A service operation that failed: `"<service>: <action>: <reason>"`, its reason alone to show.
pub fn action_failed(service: &str, action: &str, reason: impl std::fmt::Display) -> HostError {
    let reason = reason.to_string();
    HostError::failed(format!("{service}: {action}: {reason}")).with_reason(&reason)
}

/// A service's own wrong-argument errors speak to the config, so they're `Usage`.
pub fn for_config(error: HostError) -> HostError {
    if error.is_invalid() { HostError::usage(error.message) } else { error }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn wrong_arguments_speak_to_the_config() {
        let service = for_config(HostError::invalid("audio: no method 'x'"));
        assert_eq!(service.name(), "TypeError");
        assert_eq!(service.from_function("service_call").message, "audio: no method 'x'");
        assert_eq!(for_config(HostError::failed("down")).name(), "Error");
    }

    #[test]
    fn failures_carry_a_short_reason() {
        let value = action_failed("network", "join", "secrets were required").to_value();
        assert_eq!(value.string("message").unwrap(), "network: join: secrets were required");
        assert_eq!(value.string("reason").unwrap(), "Secrets were required");
    }
}
