// libpulse's info records as the service's devices and streams. A level is the loudest channel's
// volume as a percentage of the normal volume, as pavucontrol shows it.
use libpulse_binding::context::introspect::{
    SinkInfo, SinkInputInfo, SinkPortInfo, SourceInfo, SourceOutputInfo, SourcePortInfo,
};
use libpulse_binding::def::{DevicePortType, PortAvailable};
use libpulse_binding::proplist::{Proplist, properties};
use libpulse_binding::volume::{ChannelVolumes, Volume};

use super::{Device, Plugged, Port, Stream};

/// A device or stream, with its channel volumes for setting its level later.
pub struct Converted<T> {
    pub item: T,
    pub volumes: ChannelVolumes,
}

pub fn sink(info: &SinkInfo) -> Converted<Device> {
    let ports = info.ports.iter().map(sink_port).collect();
    let plugged = plugged(info.ports.iter().map(|p| p.available));
    let port = info.active_port.as_ref().and_then(|p| text(&p.name));
    let device = device(&info.name, &info.description, &info.proplist, info.volume, info.mute);
    Converted { item: Device { ports, port, plugged, ..device }, volumes: info.volume }
}

pub fn source(info: &SourceInfo) -> Converted<Device> {
    let ports = info.ports.iter().map(source_port).collect();
    let plugged = plugged(info.ports.iter().map(|p| p.available));
    let port = info.active_port.as_ref().and_then(|p| text(&p.name));
    let device = device(&info.name, &info.description, &info.proplist, info.volume, info.mute);
    Converted { item: Device { ports, port, plugged, ..device }, volumes: info.volume }
}

/// Plugged if a port says so (or there are none), unknown if one can't tell.
fn plugged(ports: impl Iterator<Item = PortAvailable>) -> Plugged {
    ports
        .fold(None, |seen, available| match (seen, available) {
            (Some(Plugged::Yes), _) | (_, PortAvailable::Yes) => Some(Plugged::Yes),
            (Some(Plugged::Unknown), _) | (_, PortAvailable::Unknown) => Some(Plugged::Unknown),
            _ => Some(Plugged::No),
        })
        .unwrap_or(Plugged::Yes)
}

pub fn sink_input(info: &SinkInputInfo) -> Converted<Stream> {
    let item = stream(info.index, &info.name, &info.proplist, info.volume, info.mute);
    Converted { item, volumes: info.volume }
}

pub fn source_output(info: &SourceOutputInfo) -> Converted<Stream> {
    let item = stream(info.index, &info.name, &info.proplist, info.volume, info.mute);
    Converted { item, volumes: info.volume }
}

/// `volumes` scaled so the loudest channel is at `percent`, keeping the balance.
pub fn scaled(mut volumes: ChannelVolumes, percent: f64) -> ChannelVolumes {
    let raw = (percent / 100.0 * f64::from(Volume::NORMAL.0)).round();
    // In range: callers clamp `percent` to the service's maximum volume.
    let raw = raw.clamp(0.0, f64::from(Volume::MAX.0)) as u32;
    volumes.scale(Volume(raw));
    volumes
}

/// `None` for a stream with no volume of its own (no channels, or invalid ones).
pub fn percent(volumes: &ChannelVolumes) -> Option<f64> {
    if volumes.len() == 0 || !volumes.is_valid() {
        return None;
    }
    let raw = f64::from(volumes.max().0) / f64::from(Volume::NORMAL.0) * 100.0;
    // Two decimals: the server's steps are finer than anything shown.
    Some((raw * 100.0).round() / 100.0)
}

fn device(
    name: &Option<std::borrow::Cow<str>>,
    description: &Option<std::borrow::Cow<str>>,
    props: &Proplist,
    volumes: ChannelVolumes,
    muted: bool,
) -> Device {
    let id = text(name).unwrap_or_default();
    let name = text(description).unwrap_or_else(|| id.clone());
    Device {
        short_name: props
            .get_str("node.nick")
            .filter(|n| !n.is_empty())
            .unwrap_or_else(|| name.clone()),
        name,
        id,
        icon: props.get_str(properties::DEVICE_ICON_NAME),
        form_factor: props.get_str(properties::DEVICE_FORM_FACTOR).filter(|f| !f.is_empty()),
        volume: percent(&volumes),
        muted,
        ports: Vec::new(),
        port: None,
        plugged: Plugged::Yes,
    }
}

fn stream(
    index: u32,
    name: &Option<std::borrow::Cow<str>>,
    props: &Proplist,
    volumes: ChannelVolumes,
    muted: bool,
) -> Stream {
    Stream {
        id: index,
        app: props.get_str(properties::APPLICATION_NAME),
        app_id: app_id(props),
        title: props.get_str(properties::MEDIA_NAME).or_else(|| text(name)),
        volume: percent(&volumes),
        muted,
        device: None,
    }
}

// The app's desktop id where the stream says, else its icon or binary, for icon lookup.
fn app_id(props: &Proplist) -> Option<String> {
    ["pipewire.access.portal.app_id", properties::APPLICATION_ID]
        .into_iter()
        .chain([properties::APPLICATION_ICON_NAME, properties::APPLICATION_PROCESS_BINARY])
        .find_map(|key| props.get_str(key).filter(|v| !v.is_empty()))
}

fn sink_port(p: &SinkPortInfo) -> Port {
    Port { kind: port_kind(p.r#type), ..port(&p.name, &p.description, p.available) }
}

fn source_port(p: &SourcePortInfo) -> Port {
    Port { kind: port_kind(p.r#type), ..port(&p.name, &p.description, p.available) }
}

fn port(
    name: &Option<std::borrow::Cow<str>>,
    description: &Option<std::borrow::Cow<str>>,
    available: PortAvailable,
) -> Port {
    let id = text(name).unwrap_or_default();
    Port {
        name: text(description).unwrap_or_else(|| id.clone()),
        id,
        available: available != PortAvailable::No,
        kind: None,
    }
}

/// A port's type in snake_case; `None` where the server doesn't know.
fn port_kind(kind: DevicePortType) -> Option<String> {
    use DevicePortType as T;
    let name = match kind {
        T::Unknown => return None,
        T::Aux => "aux",
        T::Speaker => "speaker",
        T::Headphones => "headphones",
        T::Line => "line",
        T::Mic => "mic",
        T::Headset => "headset",
        T::Handset => "handset",
        T::Earpiece => "earpiece",
        T::SPDIF => "spdif",
        T::HDMI => "hdmi",
        T::TV => "tv",
        T::Radio => "radio",
        T::Video => "video",
        T::USB => "usb",
        T::Bluetooth => "bluetooth",
        T::Portable => "portable",
        T::Handsfree => "handsfree",
        T::Car => "car",
        T::HiFi => "hifi",
        T::Phone => "phone",
        T::Network => "network",
        T::Analog => "analog",
    };
    Some(name.to_owned())
}

fn text(s: &Option<std::borrow::Cow<str>>) -> Option<String> {
    s.as_deref().map(str::to_owned)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn stereo(left: u32, right: u32) -> ChannelVolumes {
        let mut v = ChannelVolumes::default();
        v.set_len(2);
        v.get_mut()[0] = Volume(left);
        v.get_mut()[1] = Volume(right);
        v
    }

    #[test]
    fn a_device_is_plugged_by_its_best_port() {
        use PortAvailable::{No, Unknown, Yes};
        assert_eq!(plugged([].into_iter()), Plugged::Yes, "no ports: network or virtual");
        assert_eq!(plugged([No, Yes, Unknown].into_iter()), Plugged::Yes);
        assert_eq!(plugged([No, Unknown].into_iter()), Plugged::Unknown);
        assert_eq!(plugged([No, No, No].into_iter()), Plugged::No);
    }

    #[test]
    fn a_port_kind_is_its_type_and_unknown_is_none() {
        assert_eq!(port_kind(DevicePortType::Headphones).as_deref(), Some("headphones"));
        assert_eq!(port_kind(DevicePortType::HDMI).as_deref(), Some("hdmi"));
        assert_eq!(port_kind(DevicePortType::Unknown), None);
    }

    #[test]
    fn no_channels_is_an_unknown_level() {
        assert_eq!(percent(&ChannelVolumes::default()), None);
    }

    #[test]
    fn a_level_is_the_loudest_channel_and_scaling_keeps_the_balance() {
        let normal = Volume::NORMAL.0;
        let v = stereo(normal / 2, normal);
        assert_eq!(percent(&v), Some(100.0));
        let half = scaled(v, 50.0);
        assert_eq!(percent(&half), Some(50.0));
        assert!(half.get()[0].0 < half.get()[1].0, "left stays quieter");
    }
}
