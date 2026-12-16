# Examples

What a custom widget looks like against the public API. Copy a folder into `~/.config/lunebar`
and import it in `init.js` (each file's comment says how).

**Widgets don't ship CSS.** An example's look is roles, tones, emphasis, variants, sizes and
surfaces, so a theme needs no selector aimed at it. State classes stay as hooks for your own
`style.css`.

## Gallery

`gallery/` shows every part in every tone, variant, emphasis and size, and the states that can
be set without a service (selected, disabled, armed, error, loading). Use it to check a theme or
a change to the styles. Each entry on its bar opens one page as a dropdown. It uses only fake data
and local state, so it runs anywhere:

```sh
lunebar --config examples/gallery
lunebar msg open gallery_buttons   # or gallery_items, _data, _messages, _inputs, _chips, _states
```

To capture a page from a checkout without touching your session, run the bar in headless Sway
and take a screenshot with `grim`:

```sh
tools/bench/run.sh sh -c 'target/debug/lunebar --config examples/gallery & sleep 3;
  target/debug/lunebar msg open gallery_buttons; sleep 1; grim buttons.png; kill $!'
```

One run shows one color scheme: Lunebar follows GTK's `gtk-interface-color-scheme`, which the
desktop's settings portal sets. To capture the other scheme, set it in a GTK `settings.ini` and
turn the portal off for that run:

```sh
mkdir -p /tmp/light/gtk-4.0
printf '[Settings]\ngtk-interface-color-scheme=light\n' > /tmp/light/gtk-4.0/settings.ini
GDK_DEBUG=no-portals XDG_CONFIG_HOME=/tmp/light target/debug/lunebar --config examples/gallery
```
