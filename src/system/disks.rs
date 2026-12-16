// Disks (services.md, `svc.system`): the mounts of block devices from /proc/self/mounts, each
// device once, with their sizes from statvfs. Parsed here, not by procfs: its `mounts()` leaves a
// space in a path as `\040`, and statvfs on that path fails.
use std::path::Path;

/// A mounted filesystem's place and sizes, in bytes.
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Disk {
    pub mount: String,
    pub device: String,
    pub fs: String,
    pub total: u64,
    pub used: u64,
    /// What an unprivileged user can still write: less than free by the root reserve.
    pub available: u64,
}

/// A line of the mount table: `(device, mount, fs)`.
#[derive(Clone, Debug, PartialEq)]
pub struct Mount {
    pub device: String,
    pub mount: String,
    pub fs: String,
}

/// The mounts of real block devices: under `/dev/`, not loop devices (snaps, images), each device
/// once at its shortest mount path (btrfs subvolumes mount one device many times).
pub fn mounts(table: &str) -> Vec<Mount> {
    let mut found: Vec<Mount> = Vec::new();
    for mount in table.lines().filter_map(parse_line) {
        if !mount.device.starts_with("/dev/") || mount.device.starts_with("/dev/loop") {
            continue;
        }
        match found.iter_mut().find(|m| m.device == mount.device) {
            Some(m) if mount.mount.len() < m.mount.len() => *m = mount,
            Some(_) => {}
            None => found.push(mount),
        }
    }
    found.sort_by(|a, b| a.mount.cmp(&b.mount));
    found
}

fn parse_line(line: &str) -> Option<Mount> {
    let mut fields = line.split_whitespace();
    let (device, mount, fs) = (fields.next()?, fields.next()?, fields.next()?);
    Some(Mount { device: unescape(device), mount: unescape(mount), fs: fs.to_owned() })
}

// The kernel writes a space, tab, newline or backslash in a path as an octal escape (`\040`).
fn unescape(field: &str) -> String {
    let mut out = String::with_capacity(field.len());
    let mut rest = field;
    while let Some(at) = rest.find('\\') {
        out.push_str(&rest[..at]);
        let code = rest.get(at + 1..at + 4).and_then(|o| u8::from_str_radix(o, 8).ok());
        match code {
            Some(byte) => {
                out.push(char::from(byte));
                rest = &rest[at + 4..];
            }
            None => {
                out.push('\\');
                rest = &rest[at + 1..];
            }
        }
    }
    out.push_str(rest);
    out
}

/// `mount`'s sizes; `None` when it can't be read (unmounted since, or not permitted).
pub fn sizes(mount: &Mount) -> Option<Disk> {
    let stat = rustix::fs::statvfs(Path::new(&mount.mount)).ok()?;
    let block = stat.f_frsize;
    Some(Disk {
        mount: mount.mount.clone(),
        device: mount.device.clone(),
        fs: mount.fs.clone(),
        total: stat.f_blocks * block,
        used: stat.f_blocks.saturating_sub(stat.f_bfree) * block,
        available: stat.f_bavail * block,
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    const TABLE: &str = "\
proc /proc proc rw,nosuid 0 0
/dev/nvme0n1p3 / btrfs rw,subvol=/root 0 0
tmpfs /tmp tmpfs rw 0 0
/dev/nvme0n1p3 /home btrfs rw,subvol=/home 0 0
/dev/nvme0n1p1 /boot/efi vfat rw 0 0
/dev/loop0 /var/lib/snapd/snap/core squashfs ro 0 0
/dev/mapper/luks-1234 /mnt/My\\040Disk ext4 rw 0 0
tank/data /tank zfs rw 0 0
";

    #[test]
    fn block_devices_once_each_at_their_shortest_mount() {
        let found = mounts(TABLE);
        let at: Vec<(&str, &str)> =
            found.iter().map(|m| (m.mount.as_str(), m.device.as_str())).collect();
        assert_eq!(
            at,
            [
                ("/", "/dev/nvme0n1p3"),
                ("/boot/efi", "/dev/nvme0n1p1"),
                ("/mnt/My Disk", "/dev/mapper/luks-1234"),
            ],
            "no proc, tmpfs, loop, zfs dataset or second btrfs subvolume",
        );
        assert_eq!(found[0].fs, "btrfs");
    }

    #[test]
    fn escapes_are_decoded_and_a_stray_backslash_kept() {
        assert_eq!(unescape("/a\\040b\\011c"), "/a b\tc");
        assert_eq!(unescape("/a\\b"), "/a\\b");
    }

    #[test]
    fn the_root_has_sizes() {
        let root = Mount { device: "/dev/root".into(), mount: "/".into(), fs: "any".into() };
        let disk = sizes(&root).expect("/ is mounted");
        assert!(disk.total > 0 && disk.used <= disk.total && disk.available <= disk.total);
        let gone = Mount { mount: "/no/such/mount".into(), ..root };
        assert_eq!(sizes(&gone), None);
    }
}
