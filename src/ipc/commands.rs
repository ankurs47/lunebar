// The `lunebar msg` commands this bar answers, with the arguments and options each takes. The
// client checks a command line against it (a usage error, exit 2) and the bar checks each request,
// so an older bar tells a newer client what it doesn't know (ipc.md, "Socket and protocol").
use super::protocol::Request;

#[derive(Debug)]
pub struct Spec {
    pub name: &'static str,
    pub args: &'static str,
    pub max_args: usize,
    pub options: &'static [&'static str],
    pub does: &'static str,
}

pub const COMMANDS: &[Spec] = &[
    spec(
        "call",
        "[<name> [<arg>...]]",
        usize::MAX,
        "Runs a bar.ipc.on handler; no name lists them",
    ),
    spec("reload", "", 0, "Reloads the config; prints its errors if it fails"),
    spec("outputs", "", 0, "Connected outputs and the bars on them"),
    spec("services", "", 0, "Started services and their feeds"),
    spec("info", "", 0, "Version, pid, config folder, socket, backend, capabilities"),
    spec("quit", "", 0, "Quits the bar"),
];

const fn spec(name: &'static str, args: &'static str, max: usize, does: &'static str) -> Spec {
    Spec { name, args, max_args: max, options: &[], does }
}

pub fn find(name: &str) -> Option<&'static Spec> {
    COMMANDS.iter().find(|s| s.name == name)
}

/// An error when `request` isn't one of the commands, or doesn't fit it.
pub fn check(request: &Request) -> Result<&'static Spec, String> {
    let spec = find(&request.command).ok_or_else(|| {
        let names: Vec<&str> = COMMANDS.iter().map(|s| s.name).collect();
        format!("unknown command '{}'; commands: {}", request.command, names.join(", "))
    })?;
    if let Some(name) = request.options.keys().find(|k| !spec.options.contains(&k.as_str())) {
        return Err(format!("{}: unknown option --{name}", spec.name));
    }
    if request.args.len() > spec.max_args {
        let usage = format!("{} {}", spec.name, spec.args);
        return Err(format!("{}: too many arguments (usage: {})", spec.name, usage.trim_end()));
    }
    Ok(spec)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn requests_are_checked_against_their_command() {
        let req = |line: &str| Request::parse(line).unwrap();
        assert!(check(&req(r#"{"command":"call","args":["a","b","c"]}"#)).is_ok());
        assert!(
            check(&req(r#"{"command":"nope"}"#)).unwrap_err().starts_with("unknown command 'nope'")
        );
        assert_eq!(
            check(&req(r#"{"command":"services","options":{"loud":true}}"#)).err(),
            Some("services: unknown option --loud".into())
        );
        assert_eq!(
            check(&req(r#"{"command":"info","args":["x"]}"#)).err(),
            Some("info: too many arguments (usage: info)".into())
        );
    }
}
