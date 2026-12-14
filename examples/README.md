# Examples

What a custom widget looks like against the public API. Copy a folder into `~/.config/lunebar`
and import it in `init.js` (each file's comment says how).

**Widgets don't ship CSS.** An example's look is roles, tones, emphasis, variants, sizes and
surfaces, so a theme needs no selector aimed at it; the one brand-colour rule in
`stocks/stocks.css` (Yahoo's purple) is the documented exception. State classes stay as hooks for
your own `style.css`.
