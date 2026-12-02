-- Nested Hyprland for the spike. After start, add a second output with
-- `hyprctl output create headless`; outputs get 1280x720 side by side.
---@diagnostic disable: undefined-global
hl.monitor { output = "", mode = "1280x720", position = "auto-right", scale = 1 }
hl.config {
  misc = { disable_hyprland_logo = true, force_default_wallpaper = 0 },
  animations = { enabled = false },
}
