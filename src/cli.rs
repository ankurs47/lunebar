// The command line (ipc.md, "Commands"), parsed into what to do; main.rs does it.
use std::path::PathBuf;

use serde_json::{Map, Value as Json};

use crate::ipc::Request;
use crate::ipc::commands::{self, COMMANDS};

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
    Msg {
        request: Request,
        json: bool,
    },
    /// Hidden: runs a JS test module (tests/js/) in the real binary, with no bars.
    Test {
        file: PathBuf,
    },
    Version,
    Help,
}

/// The command for `args`, the program's name left out; the error is a usage message.
pub fn parse(args: &[String]) -> Result<Command, String> {
    let words: Vec<&str> = args.iter().map(String::as_str).collect();
    match words.as_slice() {
        ["--version" | "-V"] => Ok(Command::Version),
        ["--help" | "-h"] | ["help"] => Ok(Command::Help),
        ["--test", file] => Ok(Command::Test { file: PathBuf::from(file) }),
        ["check"] => Ok(Command::Check { dir: None }),
        ["check", dir] if !dir.starts_with('-') => Ok(Command::Check { dir: Some(dir.into()) }),
        ["check", ..] => Err("usage: lunebar check [<dir>]".into()),
        ["msg", rest @ ..] => parse_msg(rest),
        _ => parse_run(&words),
    }
}

fn parse_run(words: &[&str]) -> Result<Command, String> {
    let (mut config, mut replace, mut log_level) = (None, false, None);
    let mut words = words.iter();
    while let Some(word) = words.next() {
        let (flag, inline) = match word.split_once('=') {
            Some((flag, value)) => (flag, Some(value)),
            None => (*word, None::<&str>),
        };
        let mut value = || {
            inline.or_else(|| words.next().copied()).ok_or_else(|| format!("{flag} needs a value"))
        };
        match flag {
            "--config" => config = Some(PathBuf::from(value()?)),
            "--log-level" => log_level = Some(value()?.to_owned()),
            "--replace" if inline.is_none() => replace = true,
            _ => return Err(format!("unknown argument '{word}'; see lunebar --help")),
        }
    }
    Ok(Command::Run { config, replace, log_level })
}

// `msg <command> [<arg>...]`: `--json` is the client's; any other `--name[=value]` is an option,
// until a `--` after which every word is an argument (`call my_cmd -- --flag`).
fn parse_msg(words: &[&str]) -> Result<Command, String> {
    let Some((name, rest)) = words.split_first() else {
        return Err(msg_usage());
    };
    let (mut args, mut options, mut json) = (Vec::new(), Map::new(), false);
    let mut words = rest.iter();
    for word in words.by_ref() {
        match word.strip_prefix("--") {
            Some("") => break,
            Some("json") => json = true,
            Some(option) => {
                let (key, value) = match option.split_once('=') {
                    Some((key, value)) => (key, Json::from(value)),
                    None => (option, Json::Bool(true)),
                };
                options.insert(key.to_owned(), value);
            }
            None => args.push(Json::from(*word)),
        }
    }
    args.extend(words.map(|w| Json::from(*w)));
    let request = Request { command: (*name).to_owned(), args, options };
    commands::check(&request).map_err(|e| format!("{e}\n{}", msg_usage()))?;
    Ok(Command::Msg { request, json })
}

fn msg_usage() -> String {
    let lines: Vec<String> = COMMANDS
        .iter()
        .map(|c| format!("  {:<28} {}", format!("{} {}", c.name, c.args).trim_end(), c.does))
        .collect();
    format!("usage: lunebar msg <command> [--json]\n{}", lines.join("\n"))
}

pub fn help() -> String {
    format!(
        "lunebar {}: a Wayland status bar\n\n\
         usage:\n  \
         lunebar [--config <dir>] [--replace] [--log-level <spec>]\n      \
         Runs the bar. --config defaults to $XDG_CONFIG_HOME/lunebar; --replace quits a running\n      \
         bar first; --log-level is a level or sources' levels: debug, info,network=debug\n  \
         lunebar check [<dir>]\n      Loads a config without showing bars and prints its errors\n  \
         lunebar msg <command> ...\n      Talks to the running bar\n  \
         lunebar --version | --help\n\n{}",
        env!("CARGO_PKG_VERSION"),
        msg_usage()
    )
}

#[cfg(test)]
mod tests {
    use super::*;

    fn parse(line: &str) -> Result<Command, String> {
        let args: Vec<String> = line.split_whitespace().map(str::to_owned).collect();
        super::parse(&args)
    }

    #[test]
    fn running_the_bar() {
        assert_eq!(parse(""), Ok(Command::Run { config: None, replace: false, log_level: None }));
        assert_eq!(
            parse("--config /c --replace --log-level=info,network=debug"),
            Ok(Command::Run {
                config: Some("/c".into()),
                replace: true,
                log_level: Some("info,network=debug".into()),
            })
        );
        assert_eq!(
            parse("--config=/c"),
            Ok(Command::Run { config: Some("/c".into()), replace: false, log_level: None })
        );
        assert!(parse("--config").unwrap_err().contains("needs a value"));
        assert!(parse("--loud").unwrap_err().contains("unknown argument"));
    }

    #[test]
    fn checking_and_the_rest() {
        assert_eq!(parse("check"), Ok(Command::Check { dir: None }));
        assert_eq!(parse("check ~/c"), Ok(Command::Check { dir: Some("~/c".into()) }));
        assert!(parse("check a b").is_err());
        assert_eq!(parse("--version"), Ok(Command::Version));
        assert_eq!(parse("--test t.js"), Ok(Command::Test { file: "t.js".into() }));
    }

    #[test]
    fn messages_become_requests() {
        let Ok(Command::Msg { request, json }) = parse("msg call theme palette nord --json") else {
            panic!("a msg");
        };
        assert!(json);
        assert_eq!(
            request.to_line(),
            "{\"command\":\"call\",\"args\":[\"theme\",\"palette\",\"nord\"],\"options\":{}}\n"
        );
    }

    #[test]
    fn words_after_a_double_dash_are_arguments() {
        let Ok(Command::Msg { request, json }) = parse("msg call my_cmd -- --flag --json") else {
            panic!("a msg");
        };
        assert!(!json);
        assert_eq!(request.args, ["my_cmd", "--flag", "--json"]);
        assert!(request.options.is_empty());
    }

    #[test]
    fn unknown_commands_options_and_arguments_are_usage_errors() {
        assert!(parse("msg").unwrap_err().starts_with("usage"));
        assert!(parse("msg frobnicate").unwrap_err().contains("unknown command"));
        assert!(parse("msg info --loud").unwrap_err().contains("unknown option --loud"));
        assert!(parse("msg quit now").unwrap_err().contains("too many arguments"));
    }
}
