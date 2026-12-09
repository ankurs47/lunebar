// The import boundary of the built-ins (public-api-spec.md, section 11): a file in
// js/lunebar/builtins/ imports only from `../index.js`, the public API, and other built-in files.
// The allow-list holds the internal imports not yet ported (#215); it only shrinks, so an entry no
// longer used fails too.
use std::fs;
use std::path::Path;

/// `(file, import)` pairs still allowed, until the built-in is written in the public API.
const ALLOWED: &[(&str, &str)] = &[
    ("app_menu.js", "../apps.js"),
    ("app_menu.js", "../effect.js"),
    ("app_menu.js", "../icons/icon.js"),
    ("app_menu.js", "../owner.js"),
    ("app_menu.js", "../report.js"),
    ("app_menu.js", "../signal.js"),
    ("app_menu.js", "../widgets/box.js"),
    ("app_menu.js", "../widgets/branch.js"),
    ("app_menu.js", "../widgets/button.js"),
    ("app_menu.js", "../widgets/each.js"),
    ("app_menu.js", "../widgets/icon.js"),
    ("app_menu.js", "../widgets/label.js"),
    ("battery.js", "../checks.js"),
    ("battery.js", "../format.js"),
    ("battery.js", "../icons/icon.js"),
    ("battery.js", "../levels.js"),
    ("battery.js", "../signal.js"),
    ("battery.js", "../widgets/meter.js"),
    ("battery.js", "../widgets/props.js"),
    ("builtin.js", "../caps.js"),
    ("builtin.js", "../signal.js"),
    ("builtin.js", "../svc.js"),
    ("builtin.js", "../widgets/blueprint.js"),
    ("builtin.js", "../widgets/common.js"),
    ("builtin.js", "../widgets/common_props.js"),
    ("builtin.js", "../widgets/mount.js"),
    ("builtin.js", "../widgets/props.js"),
    ("clock.js", "../format.js"),
    ("clock.js", "../poll.js"),
    ("clock.js", "../widgets/label.js"),
    ("clock.js", "../widgets/props.js"),
    ("dropdowns.js", "../arguments.js"),
    ("dropdowns.js", "../checks.js"),
    ("focused_window.js", "../checks.js"),
    ("focused_window.js", "../service.js"),
    ("focused_window.js", "../signal.js"),
    ("focused_window.js", "../widgets/box.js"),
    ("focused_window.js", "../widgets/label.js"),
    ("focused_window.js", "../widgets/props.js"),
    ("mixer.js", "../format.js"),
    ("mixer.js", "../icons/icon.js"),
    ("mixer.js", "../signal.js"),
    ("mixer.js", "../widgets/box.js"),
    ("mixer.js", "../widgets/branch.js"),
    ("mixer.js", "../widgets/button.js"),
    ("mixer.js", "../widgets/each.js"),
    ("mixer.js", "../widgets/icon.js"),
    ("mixer.js", "../widgets/label.js"),
    ("mixer.js", "../widgets/revealer.js"),
    ("mixer.js", "../widgets/slider.js"),
    ("network_connection.js", "../units.js"),
    ("network_connection.js", "../widgets/box.js"),
    ("network_connection.js", "../widgets/label.js"),
    ("network_details.js", "../icons/icon.js"),
    ("network_details.js", "../widgets/box.js"),
    ("network_details.js", "../widgets/button.js"),
    ("network_details.js", "../widgets/icon.js"),
    ("network_details.js", "../widgets/label.js"),
    ("network_details.js", "../widgets/switch.js"),
    ("network.js", "../checks.js"),
    ("network.js", "../format.js"),
    ("network.js", "../icons/icon.js"),
    ("network.js", "../service.js"),
    ("network.js", "../widgets/box.js"),
    ("network.js", "../widgets/dropdown.js"),
    ("network.js", "../widgets/icon.js"),
    ("network.js", "../widgets/label.js"),
    ("network.js", "../widgets/props.js"),
    ("parts.js", "../icons/icon.js"),
    ("parts.js", "../report.js"),
    ("parts.js", "../widgets/box.js"),
    ("parts.js", "../widgets/label.js"),
    ("peripherals.js", "../checks.js"),
    ("peripherals.js", "../format.js"),
    ("peripherals.js", "../icons/icon.js"),
    ("peripherals.js", "../levels.js"),
    ("peripherals.js", "../signal.js"),
    ("peripherals.js", "../widgets/box.js"),
    ("peripherals.js", "../widgets/dropdown.js"),
    ("peripherals.js", "../widgets/each.js"),
    ("peripherals.js", "../widgets/icon.js"),
    ("peripherals.js", "../widgets/label.js"),
    ("peripherals.js", "../widgets/meter.js"),
    ("peripherals.js", "../widgets/props.js"),
    ("power_profile.js", "../checks.js"),
    ("power_profile.js", "../icons/icon.js"),
    ("power_profile.js", "../widgets/box.js"),
    ("power_profile.js", "../widgets/button.js"),
    ("power_profile.js", "../widgets/cycle.js"),
    ("power_profile.js", "../widgets/each.js"),
    ("power_profile.js", "../widgets/icon.js"),
    ("power_profile.js", "../widgets/label.js"),
    ("power_profile.js", "../widgets/props.js"),
    ("taskbar.js", "../checks.js"),
    ("taskbar.js", "../signal.js"),
    ("taskbar.js", "../widgets/box.js"),
    ("taskbar.js", "../widgets/button.js"),
    ("taskbar.js", "../widgets/dropdown.js"),
    ("taskbar.js", "../widgets/each.js"),
    ("taskbar.js", "../widgets/props.js"),
    ("tray.js", "../checks.js"),
    ("tray.js", "../icons/icon.js"),
    ("tray.js", "../report.js"),
    ("tray.js", "../signal.js"),
    ("tray.js", "../widgets/box.js"),
    ("tray.js", "../widgets/button.js"),
    ("tray.js", "../widgets/dropdown.js"),
    ("tray.js", "../widgets/each.js"),
    ("tray.js", "../widgets/icon.js"),
    ("tray.js", "../widgets/props.js"),
    ("tray_menu.js", "../icons/icon.js"),
    ("tray_menu.js", "../report.js"),
    ("tray_menu.js", "../signal.js"),
    ("tray_menu.js", "../widgets/box.js"),
    ("tray_menu.js", "../widgets/branch.js"),
    ("tray_menu.js", "../widgets/button.js"),
    ("tray_menu.js", "../widgets/each.js"),
    ("tray_menu.js", "../widgets/icon.js"),
    ("tray_menu.js", "../widgets/label.js"),
    ("tray_menu.js", "../widgets/separator.js"),
    ("urgent.js", "../icons/icon.js"),
    ("urgent.js", "../signal.js"),
    ("urgent.js", "../widgets/button.js"),
    ("urgent.js", "../widgets/each.js"),
    ("urgent.js", "../widgets/icon.js"),
    ("volume.js", "../checks.js"),
    ("volume.js", "../format.js"),
    ("volume.js", "../signal.js"),
    ("volume.js", "../widgets/box.js"),
    ("volume.js", "../widgets/dropdown.js"),
    ("volume.js", "../widgets/meter.js"),
    ("volume.js", "../widgets/props.js"),
    ("vpn_profiles.js", "../report.js"),
    ("vpn_profiles.js", "../signal.js"),
    ("vpn_profiles.js", "../widgets/box.js"),
    ("vpn_profiles.js", "../widgets/each.js"),
    ("vpn_profiles.js", "../widgets/label.js"),
    ("vpn_profiles.js", "../widgets/spinner.js"),
    ("vpn_profiles.js", "../widgets/switch.js"),
    ("wifi_networks.js", "../format.js"),
    ("wifi_networks.js", "../icons/icon.js"),
    ("wifi_networks.js", "../report.js"),
    ("wifi_networks.js", "../signal.js"),
    ("wifi_networks.js", "../widgets/box.js"),
    ("wifi_networks.js", "../widgets/button.js"),
    ("wifi_networks.js", "../widgets/each.js"),
    ("wifi_networks.js", "../widgets/icon.js"),
    ("wifi_networks.js", "../widgets/label.js"),
    ("wifi_networks.js", "../widgets/spinner.js"),
    ("windows.js", "../icons/icon.js"),
    ("windows.js", "../widgets/icon.js"),
    ("workspaces.js", "../checks.js"),
    ("workspaces.js", "../service.js"),
    ("workspaces.js", "../signal.js"),
    ("workspaces.js", "../widgets/box.js"),
    ("workspaces.js", "../widgets/button.js"),
    ("workspaces.js", "../widgets/common.js"),
    ("workspaces.js", "../widgets/each.js"),
    ("workspaces.js", "../widgets/label.js"),
    ("workspaces.js", "../widgets/props.js"),
];

/// The modules a file's `import ... from '...'` and `export ... from '...'` statements name.
fn imports(source: &str) -> Vec<String> {
    let mut found = Vec::new();
    let mut statement = false;
    for line in source.lines() {
        let line = line.trim_start();
        if line.starts_with("import ") || line.starts_with("export ") {
            statement = true;
        }
        if !statement {
            continue;
        }
        let quoted = line.split_once("from '").or_else(|| line.split_once("import '"));
        if let Some((_, rest)) = quoted
            && let Some((module, _)) = rest.split_once('\'')
        {
            found.push(module.to_owned());
        }
        if line.ends_with(';') {
            statement = false;
        }
    }
    found
}

fn allowed(module: &str) -> bool {
    module == "../index.js" || (module.starts_with("./") && !module[2..].contains('/'))
}

#[test]
fn builtins_import_only_the_public_api() {
    let dir = Path::new(env!("CARGO_MANIFEST_DIR")).join("js/lunebar/builtins");
    let mut used = Vec::new();
    let mut wrong = Vec::new();
    for entry in fs::read_dir(&dir).expect("the built-ins' folder").flatten() {
        let name = entry.file_name().to_string_lossy().into_owned();
        let source = fs::read_to_string(entry.path()).expect("a built-in's source");
        for module in imports(&source).into_iter().filter(|m| !allowed(m)) {
            match ALLOWED.iter().find(|&&(f, m)| f == name && m == module) {
                Some(pair) => used.push(*pair),
                None => wrong.push(format!("{name}: {module}")),
            }
        }
    }
    assert!(wrong.is_empty(), "built-ins importing past the public API:\n{}", wrong.join("\n"));
    let stale: Vec<_> = ALLOWED.iter().filter(|p| !used.contains(p)).collect();
    assert!(stale.is_empty(), "allow-list entries no longer used, to remove: {stale:?}");
}

#[test]
fn imports_are_read_from_one_and_several_lines() {
    let source = "import { a } from '../a.js';\nimport {\n    b,\n} from './b.js';\n// from 'c'\n";
    assert_eq!(imports(source), ["../a.js", "./b.js"]);
}
