// DDC/CI through ddcutil: `detect --terse` lists the monitors, `getvcp 10 --brief` reads the
// brightness (VCP feature 0x10), `setvcp 10 <n> --noverify` writes it. Each run is an async
// subprocess with a timeout, so the main thread never waits on the I²C bus (about 0.05 s a call).
use std::ffi::OsStr;
use std::time::Duration;

use gtk::gio;
use gtk::glib;

use super::backlight::connector_name;

const DETECT_TIMEOUT: Duration = Duration::from_secs(15);
const CALL_TIMEOUT: Duration = Duration::from_secs(5);

/// A monitor `detect` found.
#[derive(Clone, Debug, PartialEq)]
pub(super) struct Monitor {
    pub bus: u32,
    pub model: String,
    pub output: Option<String>,
}

/// The monitors that answer DDC/CI; empty without ddcutil.
pub(super) async fn detect() -> Result<Vec<Monitor>, String> {
    Ok(parse_detect(&run(&["detect", "--terse"], DETECT_TIMEOUT).await?))
}

/// The brightness of the monitor on `bus`: `(current, max)`.
pub(super) async fn read(bus: u32) -> Result<(u32, u32), String> {
    let bus = bus.to_string();
    let text = run(&on_bus(&bus, &["getvcp", "10", "--brief"]), CALL_TIMEOUT).await?;
    parse_vcp(&text).ok_or_else(|| format!("unexpected getvcp output: {}", text.trim()))
}

pub(super) async fn write(bus: u32, raw: u32) -> Result<(), String> {
    let (bus, raw) = (bus.to_string(), raw.to_string());
    run(&on_bus(&bus, &["setvcp", "10", &raw, "--noverify"]), CALL_TIMEOUT).await.map(drop)
}

/// `command` on a monitor `detect` found. `detect` already ran ddcutil's DDC checks; repeating
/// them on every call takes about 10 more I²C transfers, 5x the time and CPU of a read alone.
fn on_bus<'a>(bus: &'a str, command: &[&'a str]) -> Vec<&'a str> {
    ["--bus", bus, "--skip-ddc-checks"].into_iter().chain(command.iter().copied()).collect()
}

async fn run(args: &[&str], limit: Duration) -> Result<String, String> {
    let argv: Vec<&OsStr> =
        std::iter::once("ddcutil").chain(args.iter().copied()).map(OsStr::new).collect();
    let flags = gio::SubprocessFlags::STDOUT_PIPE | gio::SubprocessFlags::STDERR_PIPE;
    let process = gio::Subprocess::newv(&argv, flags).map_err(|e| e.message().to_owned())?;
    let output = process.communicate_utf8_future(None);
    let Ok(result) = glib::future_with_timeout(limit, output).await else {
        process.force_exit();
        return Err(format!("ddcutil {} timed out", args.join(" ")));
    };
    let (stdout, stderr) = result.map_err(|e| e.message().to_owned())?;
    if !process.is_successful() {
        let reason = stderr.as_deref().map(str::trim).filter(|s| !s.is_empty());
        return Err(reason.unwrap_or("ddcutil failed").to_owned());
    }
    Ok(stdout.map(Into::into).unwrap_or_default())
}

/// The valid displays of `detect --terse`, each a block opening `Display <n>`; `Invalid display`
/// and `Phantom display` blocks are left out.
pub(super) fn parse_detect(text: &str) -> Vec<Monitor> {
    let mut monitors = Vec::new();
    let mut current: Option<(Option<u32>, String, Option<String>)> = None;
    for line in text.lines() {
        if !line.starts_with(char::is_whitespace) {
            monitors.extend(current.take().and_then(monitor));
            current = line.starts_with("Display ").then(Default::default);
            continue;
        }
        let Some((key, value)) = line.trim().split_once(':') else { continue };
        let Some((bus, model, output)) = current.as_mut() else { continue };
        let value = value.trim();
        match key {
            "I2C bus" => *bus = value.strip_prefix("/dev/i2c-").and_then(|n| n.parse().ok()),
            "DRM connector" | "DRM_connector" => *output = connector_name(value),
            "Monitor" => *model = value.split(':').nth(1).unwrap_or("").trim().to_owned(),
            _ => {}
        }
    }
    monitors.extend(current.and_then(monitor));
    monitors
}

fn monitor((bus, model, output): (Option<u32>, String, Option<String>)) -> Option<Monitor> {
    Some(Monitor { bus: bus?, model, output })
}

/// `VCP 10 C 50 100` → `(50, 100)`.
pub(super) fn parse_vcp(text: &str) -> Option<(u32, u32)> {
    let mut words = text.split_whitespace();
    let header = (words.next()?, words.next()?, words.next()?);
    if header != ("VCP", "10", "C") {
        return None;
    }
    let current = words.next()?.parse().ok()?;
    let max = words.next()?.parse::<u32>().ok().filter(|m| *m > 0)?;
    Some((current, max))
}

#[cfg(test)]
mod tests {
    use super::*;

    const DETECT: &str = "\
Display 1
   I2C bus:  /dev/i2c-6
   DRM connector:           card1-DP-2
   Monitor:                 DEL:DELL U2723QE:ABC123

Invalid display
   I2C bus:  /dev/i2c-7
   DRM connector:           card1-HDMI-A-1
   Monitor:                 GSM:LG TV:

Display 2
   I2C bus:  /dev/i2c-9
   DRM_connector:           card0-HDMI-A-2
   Monitor:                 GSM:LG ULTRAFINE:
";

    #[test]
    fn detect_lists_valid_displays_with_bus_model_and_connector() {
        let monitors = parse_detect(DETECT);
        let summary: Vec<_> =
            monitors.iter().map(|m| (m.bus, m.model.as_str(), m.output.as_deref())).collect();
        assert_eq!(
            summary,
            [(6, "DELL U2723QE", Some("DP-2")), (9, "LG ULTRAFINE", Some("HDMI-A-2"))]
        );
        assert!(parse_detect("No displays found.\n").is_empty());
    }

    #[test]
    fn calls_on_a_detected_bus_skip_the_ddc_checks() {
        assert_eq!(
            on_bus("6", &["getvcp", "10", "--brief"]),
            ["--bus", "6", "--skip-ddc-checks", "getvcp", "10", "--brief"]
        );
    }

    #[test]
    fn getvcp_brief_gives_current_and_max() {
        assert_eq!(parse_vcp("VCP 10 C 50 100\n"), Some((50, 100)));
        assert_eq!(parse_vcp("VCP 10 ERR\n"), None);
        assert_eq!(parse_vcp("VCP 10 C 5 0"), None);
    }
}
