-- Callbacks the spike runs. Each one is started by Rust as a coroutine.
-- `bar` is set by the spike before this file loads.
---@diagnostic disable: undefined-global

-- Suspends twice (sleep, then a fake HTTP GET), then checks that an async error is catchable.
function sequential()
  local t0 = bar.now_ms()
  bar.sleep(50)
  local slept = bar.now_ms() - t0
  local body = bar.http.get("https://example.com/a")
  local ok, err = pcall(bar.http.get, "fail://x")
  return { slept = slept, body = body, pcall_ok = ok, pcall_err = tostring(err) }
end

function concurrent(i)
  bar.sleep(200 + (i * 37) % 800)
  return bar.http.get("https://example.com/" .. i)
end

function runaway()
  while true do
  end
end

-- Runaway code in a later slice, after the coroutine has been suspended and resumed once.
function runaway_after_resume()
  bar.sleep(20)
  local n = 0
  while true do
    n = n + 1
  end
end

function alive()
  bar.sleep(10)
  return "alive"
end

-- An async call inside the user's own coroutine.wrap: the yield lands in the wrong coroutine.
function inside_user_coroutine()
  local co = coroutine.wrap(function()
    bar.sleep(10)
    return "done"
  end)
  return co()
end

-- Clicked from GTK: a signal handler that suspends.
function on_click()
  bar.sleep(30)
  return "clicked"
end
