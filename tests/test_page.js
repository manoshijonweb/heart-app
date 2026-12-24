// Runs the real script from page.h against a fake page and a fake board.
const fs = require("fs"), vm = require("vm"), path = require("path");
const html = fs.readFileSync(path.join(__dirname, "../C3_heartbeat/page.h"), "utf8");
const code = html.match(/<script>([\s\S]*?)<\/script>/)[1];
let failures = 0;
const check = (ok, msg) => { if (!ok) { failures++; console.log("FAIL " + msg); } };
const flush = async () => { for (let i = 0; i < 30; i++) await new Promise(r => setImmediate(r)); };

function open(board) {
  const els = {}, timers = []; let now = 1e6, tick;
  const el = id => els[id] ??= { id, innerText: "", value: "30", checked: id === "auto", disabled: false, hidden: false, cls: new Set(), clientWidth: 400, pause() {}, play: async () => {},
    classList: { toggle(c, on) { on ? els[id].cls.add(c) : els[id].cls.delete(c); } }, getContext: () => new Proxy({}, { get: () => () => {}, set: () => true }) };
  const sent = [];
  const fetch = (url, opt = {}) => new Promise((res, rej) => {
    sent.push(url);
    opt.signal?.addEventListener("abort", () => rej(new Error("aborted")));
    if (board.mode_ === "hang") return;
    if (board.mode_ === "down") return rej(new Error("down"));
    const body = board.reply(url); const go = () => res({ ok: true, json: async () => body, blob: async () => ({}) });
    board.delay ? board.delay.push(go) : go();
  });
  const ctx = vm.createContext({ document: { getElementById: el, querySelectorAll: () => ["m0", "m1", "m2", "auto", "gain"].map(el) }, fetch, AbortController, console: { log() {} },
    URL: { createObjectURL: () => "blob:x", revokeObjectURL() {} }, Date: { now: () => now }, setInterval: f => { tick = f; },
    setTimeout: (f, ms) => { const t = { f, at: now + ms }; timers.push(t); return t; }, clearTimeout: t => { const i = timers.indexOf(t); if (i >= 0) timers.splice(i, 1); } });
  vm.runInContext(code, ctx);
  const run = async ms => { for (const end = now + ms; now < end;) { now += 200; for (const t of timers.filter(t => t.at <= now)) { timers.splice(timers.indexOf(t), 1); t.f(); } tick(); await flush(); } };
  return { el, ctx, run, sent, active: () => [0, 1, 2].find(i => el("m" + i).cls.has("active")) };
}
function makeBoard() {
  const b = { mode: 0, auto: 1, gain: 30, bpm: 72, quality: 0.8, mic: 1, ready: 1, recording: 0 };
  b.reply = url => { const u = new URL(url, "http://x"), q = u.searchParams;
    if (u.pathname === "/set") { if (b.recording) return { ok: false, error: "recording" }; for (const k of ["mode", "auto", "gain"]) if (q.has(k)) b[k] = +q.get(k); return { ok: true }; }
    if (u.pathname === "/data") return { ...b, rms: 0, peak: 0, db: -50, windowMs: 5000, wmin: [0, 0], wmax: [0, 0] };
    return {}; };
  return b;
}
(async () => {
  let b = makeBoard(), p = open(b); await p.run(400);
  check(p.el("bpm").innerText === "72 BPM", "shows bpm: " + p.el("bpm").innerText);
  for (const how of ["down", "hang"]) {
    b.mode_ = how; await p.run(8000);
    check(p.el("bpm").innerText === "Not connected", how + " still shows " + p.el("bpm").innerText);
    b.mode_ = ""; await p.run(6000);
    check(p.el("bpm").innerText === "72 BPM", how + " recovers: " + p.el("bpm").innerText);
  }
  b.mic = 0; b.bpm = 0; await p.run(400); check(/Microphone not detected/.test(p.el("bpm").innerText), "mic: " + p.el("bpm").innerText);
  b.mic = 1; b.ready = 0; await p.run(400); check(/Listening/.test(p.el("bpm").innerText), "listening: " + p.el("bpm").innerText);
  b.ready = 1; await p.run(400); check(p.el("bpm").innerText === "No clear heartbeat", "none: " + p.el("bpm").innerText);

  // Two phones
  b = makeBoard(); const A = open(b), B = open(b); await A.run(400); await B.run(400);
  A.ctx.setMode(1); await A.run(400); await B.run(400);
  check(b.mode === 1 && A.active() === 1 && B.active() === 1, "second phone follows filter: " + B.active());
  B.el("gain").value = "45"; B.ctx.slide(); B.ctx.sendGain(); await B.run(400); await A.run(400);
  check(b.mode === 1 && b.gain === 45 && b.auto === 0, "gain change leaves filter alone " + JSON.stringify([b.mode, b.gain, b.auto]));
  check(A.el("gain").value == 45 && A.el("auto").checked === false, "first phone follows gain");
  // Board restarts
  b.mode = 0; b.auto = 1; b.gain = 30; await A.run(400); check(A.active() === 0 && A.el("auto").checked, "follows a restarted board");
  // Refused while another phone records
  b.recording = 1; A.ctx.setMode(2); await A.run(600); check(A.active() === 0, "refused change is undone: " + A.active()); b.recording = 0;
  // Tap before the first reply, with an old reply still on its way
  b = makeBoard(); b.delay = []; p = open(b); await p.run(200); const old = b.delay.splice(0);
  p.ctx.setMode(1); await flush(); b.delay.splice(0).forEach(f => f()); await flush(); old.forEach(f => f()); await flush();
  check(p.active() === 1, "old reply does not undo a tap: " + p.active());
  b.delay = null; await p.run(400); check(b.mode === 1 && p.active() === 1, "tap kept");
  if (!failures) console.log("all page tests passed");
  process.exit(failures ? 1 : 0);
})();
