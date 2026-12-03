# Config format

Decision: **Lua as the only config language**, with `init.lua` as the entry point, plus **CSS files** for styling. `init.lua` returns a table and can `require` any other Lua file in the config folder, so a config can be one file or many. Lua reads as declaratively as TOML for simple settings, and it holds custom widgets and per-monitor logic without a second language.

| Format | Simple settings | Nested widget trees | Logic and custom widgets | Verdict |
| --- | --- | --- | --- | --- |
| **Lua** | Good (table literals) | Good | Yes, in-process | **Chosen** |
| TOML | Excellent | Poor (`[[a.b.c]]` arrays) | No, needs a second language | Rejected; Ironbar ended up with TOML + Lua |
| KDL | Good (familiar from Niri) | Good | No | Rejected |
| YAML | Good | Good | No | Rejected: indentation pitfalls, `no` becomes false |
| JSON | Fair | Fair | No | Rejected: no comments |

Example `~/.config/lunebar/init.lua`:

```lua
local bar = require("bar")
local w, svc = bar.widgets, bar.services

-- A custom widget: polled in-process, with a rich dropdown.
-- The tree is built once; properties given as functions re-run when the signals they read change.
local notifs = bar.poll { every = "2m", init = {}, fn = function()
  local r = bar.http.get("https://api.github.com/notifications",
    { headers = { Authorization = "Bearer " .. bar.secret("gh_token") } })
  return bar.json.decode(r.body)
end }  -- a signal

local github = w.button {
  name  = "github", icon = "github",
  label = function() local n = #notifs:get(); return n > 0 and tostring(n) or nil end,
  class = function() return #notifs:get() > 0 and "alert" or nil end,
  dropdown = function()  -- built each time it opens
    return w.each { items = notifs, key = "id", row = function(n)  -- n: a signal for one item
      return w.row {
        w.label { text = n:map(function(x) return x.subject.title end) },
        w.label { text = n:map(function(x) return x.repository.name end), class = "muted" },
      }
    end }
  end,
}

return {
  bars = { {
    output = "*", position = "top", height = 32,
    left   = { w.workspaces {}, w.focused_window { max_chars = 50 } },
    center = { w.clock { format = "%a %d %b  %H:%M" } },  -- built-in dropdown: the calendar
    right  = { github, w.tray {}, w.volume { scroll_step = 5 },
               w.network {}, w.battery { dropdown = false } },
  } },
  style = { "style.css", "~/.cache/matugen/colors.css" },  -- hot-reloaded
}
```

## Splitting the config into files

The config folder is on Lua's module path, so `require("widgets.github")` loads `widgets/github.lua`. Hot reload watches every file that was loaded, not just `init.lua`. CSS splits the same way with `@import`.

```
~/.config/lunebar/
├── init.lua            -- entry point: returns { bars = ..., style = ... }
├── bars.lua            -- layouts, per monitor
├── widgets/
│   ├── github.lua      -- one custom widget per file
│   └── home_assistant.lua
├── hosts/
│   └── laptop.lua      -- per-machine overrides
├── style.css           -- @import "colors.css"; @import "widgets.css";
└── widgets.css
```

```lua
-- init.lua
local bar  = require("bar")
local bars = require("bars")
local host = bar.try_require("hosts." .. bar.hostname())  -- nil if absent

return bar.merge({ bars = bars, style = { "style.css" } }, host)
```

```lua
-- widgets/github.lua
local w = require("bar").widgets
return w.button { name = "github", ... }
```
