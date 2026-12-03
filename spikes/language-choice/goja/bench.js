function fib(n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
function tables(n) {
  let states = {}; for (let i = 1; i <= 300; i++) states["sensor.e" + i] = "on";
  for (let j = 1; j <= n; j++) {
    const nw = {}; for (const k in states) nw[k] = states[k];
    nw["sensor.e" + (j % 300 + 1)] = String(j); states = nw;
  }
}
function strings(n) { const parts = []; for (let i = 1; i <= n; i++) parts.push(("item:" + i).toUpperCase()); return parts.join(",").length; }
function closures(n) {
  let acc = 0; const list = []; for (let i = 1; i <= 1000; i++) list.push(i);
  for (let r = 0; r < n; r++) { const m = []; for (let i = 0; i < list.length; i++) m[i] = (x => x * 2)(list[i]); acc += m.length; }
  return acc;
}
function mkstates(n) { const t = {}; for (let i = 1; i <= n; i++) t["sensor.e" + i] = "on"; return t; }
function on_event(states, text) {
  const t = JSON.parse(text).event.variables.trigger;
  const nw = {}; for (const k in states) nw[k] = states[k];
  nw[t.entity_id] = t.to_state ? t.to_state.state : "unknown"; return nw;
}
globalThis.B = { fib: () => fib(30), tables: () => tables(5000), strings: () => strings(200000), closures: () => closures(2000) };
