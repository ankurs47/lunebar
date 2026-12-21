// The command line (ipc.md, "Commands"), parsed by clap into what to do; main.rs does it.
use std::path::PathBuf;

use clap::{Args, Parser, Subcommand};
use serde_json::{Map, Value as Json};

use crate::ipc::Request;

#[derive(Debug, PartialEq)]
pub enum Command {
    Run {
        config: Option<PathBuf>,
        replace: bool,
        log_level: Option<String>,
    },
    Check {
        dir: Option<PathBuf>,
    },
    Init {
        dir: Option<PathBuf>,
        types_only: bool,
    },
    Msg {
        request: Request,
        json: bool,
    },
    /// `lunebar secret set|clear <name>`: a keyring secret for `bar.secret`.
    Secret {
        action: SecretAction,
        name: String,
    },
    /// Hidden: runs a JS test module (tests/js/) in the real binary, with no bars.
    Test {
        file: PathBuf,
    },
}

/// The command for `args`, the program's name first. The error prints the usage, or the help or
/// version when asked for, and exits with clap's status (2 for a usage error).
pub fn parse<I: IntoIterator<Item = String>>(args: I) -> Result<Command, clap::Error> {
    let cli = Cli::try_parse_from(args)?;
    Ok(match (cli.command, cli.test) {
        (Some(Sub::Check { dir }), _) => Command::Check { dir },
        (Some(Sub::Init { dir, types }), _) => Command::Init { dir, types_only: types },
        (Some(Sub::Msg { json, command }), _) => Command::Msg { request: command.request(), json },
        (Some(Sub::Secret { action, name }), _) => Command::Secret { action, name },
        (None, Some(file)) => Command::Test { file },
        (None, None) => {
            Command::Run { config: cli.config, replace: cli.replace, log_level: cli.log_level }
        }
    })
}

/// A Wayland status bar.
#[derive(Parser)]
#[command(name = "lunebar", version = env!("LUNEBAR_VERSION"), args_conflicts_with_subcommands = true)]
struct Cli {
    #[command(subcommand)]
    command: Option<Sub>,
    /// The config folder [default: $XDG_CONFIG_HOME/lunebar]
    #[arg(long, value_name = "DIR")]
    config: Option<PathBuf>,
    /// Quits a bar running on this display first
    #[arg(long)]
    replace: bool,
    /// A level, or sources' levels: debug, info,network=debug
    #[arg(long, value_name = "SPEC")]
    log_level: Option<String>,
    #[arg(long, value_name = "FILE", hide = true, exclusive = true)]
    test: Option<PathBuf>,
}

#[derive(Subcommand)]
enum Sub {
    /// Loads a config without showing bars and prints its errors
    Check { dir: Option<PathBuf> },
    /// Writes a starter config and the types an editor checks it with; keeps files that exist
    Init {
        /// The config folder [default: $XDG_CONFIG_HOME/lunebar]
        dir: Option<PathBuf>,
        /// Rewrites only types/, as after an upgrade
        #[arg(long)]
        types: bool,
    },
    /// Talks to the running bar
    Msg {
        /// Prints the bar's reply as JSON
        #[arg(long, global = true)]
        json: bool,
        #[command(subcommand)]
        command: Msg,
    },
    /// Stores or removes a keyring secret for bar.secret
    Secret {
        action: SecretAction,
        /// The secret's name, as bar.secret takes it
        name: String,
    },
}

#[derive(Clone, Copy, Debug, PartialEq, clap::ValueEnum)]
pub enum SecretAction {
    /// Stores the secret read from stdin
    Set,
    /// Removes the secret
    Clear,
}

/// The `msg` commands; each becomes a request named after it (ipc.md, "Socket and protocol").
#[derive(Subcommand)]
enum Msg {
    /// Opens a dropdown, on the focused output by default
    Open(Dropdown),
    /// Closes a dropdown; no name closes the open one
    Close(MaybeDropdown),
    /// Opens a dropdown, or closes it when it's open
    Toggle(Dropdown),
    /// Shows, hides or toggles bars; every bar on every output by default
    Bar(BarVisibility),
    /// Runs a bar.ipc.on handler; no name lists them. Words after `--` are arguments
    Call { name: Option<String>, args: Vec<String> },
    /// Reloads the config; prints its errors if it fails
    Reload,
    /// Connected outputs and the bars on them
    Outputs,
    /// Started services and their feeds
    Services,
    /// Version, pid, config folder, socket, backend, capabilities
    Info,
    /// Quits the bar
    Quit,
}

#[derive(Args)]
struct Dropdown {
    /// The widget's name
    name: String,
    /// The output's connector [default: the focused one]
    #[arg(long, value_name = "OUTPUT")]
    output: Option<String>,
}

#[derive(Args)]
struct MaybeDropdown {
    /// The widget's name [default: the open one]
    name: Option<String>,
    /// The output's connector [default: the focused one]
    #[arg(long, value_name = "OUTPUT")]
    output: Option<String>,
}

#[derive(Args)]
struct BarVisibility {
    action: BarAction,
    /// The bar's name [default: every bar]
    bar: Option<String>,
    /// The output's connector [default: every output]
    #[arg(long, value_name = "OUTPUT")]
    output: Option<String>,
}

#[derive(Clone, Copy, Debug, PartialEq, clap::ValueEnum)]
enum BarAction {
    Show,
    Hide,
    /// Hides them if any shows, else shows them
    Toggle,
}

impl BarAction {
    fn name(self) -> &'static str {
        match self {
            BarAction::Show => "show",
            BarAction::Hide => "hide",
            BarAction::Toggle => "toggle",
        }
    }
}

impl Msg {
    fn request(self) -> Request {
        let (command, args, output) = match self {
            Msg::Open(d) => ("open", vec![d.name], d.output),
            Msg::Close(d) => ("close", d.name.into_iter().collect(), d.output),
            Msg::Toggle(d) => ("toggle", vec![d.name], d.output),
            Msg::Bar(b) => {
                let args = std::iter::once(b.action.name().to_owned()).chain(b.bar).collect();
                ("bar", args, b.output)
            }
            Msg::Call { name, args } => ("call", name.into_iter().chain(args).collect(), None),
            Msg::Reload => ("reload", vec![], None),
            Msg::Outputs => ("outputs", vec![], None),
            Msg::Services => ("services", vec![], None),
            Msg::Info => ("info", vec![], None),
            Msg::Quit => ("quit", vec![], None),
        };
        let options: Map<String, Json> =
            output.map(|o| ("output".into(), o.into())).into_iter().collect();
        Request {
            command: command.into(),
            args: args.into_iter().map(Json::from).collect(),
            options,
        }
    }
}

#[cfg(test)]
mod tests {
    use clap::error::ErrorKind;

    use super::*;

    fn parse(line: &str) -> Result<Command, clap::Error> {
        super::parse(std::iter::once("lunebar").chain(line.split_whitespace()).map(str::to_owned))
    }

    fn msg(line: &str) -> (Request, bool) {
        match parse(line) {
            Ok(Command::Msg { request, json }) => (request, json),
            other => panic!("{line}: not a msg: {other:?}"),
        }
    }

    fn error(line: &str) -> ErrorKind {
        parse(line).map(|c| panic!("{line}: parsed as {c:?}")).unwrap_err().kind()
    }

    #[test]
    fn running_the_bar() {
        assert_eq!(
            parse("").unwrap(),
            Command::Run { config: None, replace: false, log_level: None }
        );
        assert_eq!(
            parse("--config /c --replace --log-level=info,network=debug").unwrap(),
            Command::Run {
                config: Some("/c".into()),
                replace: true,
                log_level: Some("info,network=debug".into()),
            }
        );
        assert_eq!(error("--config"), ErrorKind::InvalidValue);
        assert_eq!(error("--loud"), ErrorKind::UnknownArgument);
    }

    #[test]
    fn checking_testing_help_and_version() {
        assert_eq!(parse("check").unwrap(), Command::Check { dir: None });
        assert_eq!(parse("check ~/c").unwrap(), Command::Check { dir: Some("~/c".into()) });
        assert_eq!(error("check a b"), ErrorKind::UnknownArgument);
        assert_eq!(parse("--test t.js").unwrap(), Command::Test { file: "t.js".into() });
        assert_eq!(error("--test t.js --replace"), ErrorKind::ArgumentConflict);
        assert_eq!(error("--version"), ErrorKind::DisplayVersion);
        assert_eq!(error("--help"), ErrorKind::DisplayHelp);
    }

    #[test]
    fn init_takes_a_folder_and_types() {
        assert_eq!(parse("init").unwrap(), Command::Init { dir: None, types_only: false });
        assert_eq!(
            parse("init ~/c --types").unwrap(),
            Command::Init { dir: Some("~/c".into()), types_only: true }
        );
        assert_eq!(error("init --force"), ErrorKind::UnknownArgument);
    }

    #[test]
    fn messages_become_requests() {
        let (request, json) = msg("msg call theme palette nord --json");
        assert!(json);
        assert_eq!(
            request.to_line(),
            "{\"command\":\"call\",\"args\":[\"theme\",\"palette\",\"nord\"],\"options\":{}}\n"
        );
        assert_eq!(msg("msg --json info"), (msg("msg info --json").0, true));
    }

    #[test]
    fn words_after_a_double_dash_are_arguments() {
        let (request, json) = msg("msg call my_cmd -- --flag --json");
        assert!(!json);
        assert_eq!(request.args, ["my_cmd", "--flag", "--json"]);
    }

    #[test]
    fn dropdown_commands_take_a_name_and_an_output() {
        for line in ["msg toggle clock --output DP-1", "msg toggle --output=DP-1 clock"] {
            let (request, _) = msg(line);
            assert_eq!(
                (request.command.as_str(), &request.args[..]),
                ("toggle", &["clock".into()][..])
            );
            assert_eq!(request.options["output"], "DP-1");
        }
        assert!(msg("msg close").0.args.is_empty());
        assert_eq!(error("msg open"), ErrorKind::MissingRequiredArgument);
        assert_eq!(error("msg toggle clock --output"), ErrorKind::InvalidValue);
    }

    #[test]
    fn bar_visibility_takes_an_action_a_bar_and_an_output() {
        let (request, _) = msg("msg bar hide main --output DP-1");
        assert_eq!(request.command, "bar");
        assert_eq!(request.args, ["hide", "main"]);
        assert_eq!(request.options["output"], "DP-1");
        let (request, _) = msg("msg bar toggle");
        assert_eq!(request.args, ["toggle"]);
        assert!(request.options.is_empty());
        let (request, _) = msg("msg bar show --output DP-1");
        assert_eq!(request.args, ["show"]);
        assert_eq!(request.options["output"], "DP-1");
        assert_eq!(error("msg bar"), ErrorKind::MissingRequiredArgument);
        assert_eq!(error("msg bar flip"), ErrorKind::InvalidValue);
    }

    #[test]
    fn unknown_commands_options_and_arguments_are_usage_errors() {
        assert_eq!(error("msg"), ErrorKind::DisplayHelpOnMissingArgumentOrSubcommand);
        assert_eq!(error("msg frobnicate"), ErrorKind::InvalidSubcommand);
        assert_eq!(error("msg info --loud"), ErrorKind::UnknownArgument);
        assert_eq!(error("msg quit now"), ErrorKind::UnknownArgument);
    }

    #[test]
    fn secrets_are_set_or_cleared_by_name() {
        assert_eq!(
            parse("secret set gh_token").unwrap(),
            Command::Secret { action: SecretAction::Set, name: "gh_token".into() }
        );
        assert_eq!(
            parse("secret clear gh_token").unwrap(),
            Command::Secret { action: SecretAction::Clear, name: "gh_token".into() }
        );
        assert_eq!(error("secret get gh_token"), ErrorKind::InvalidValue);
        assert_eq!(error("secret set"), ErrorKind::MissingRequiredArgument);
    }
}
