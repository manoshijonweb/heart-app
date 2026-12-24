// A pretend board: it makes up a heartbeat and answers the page the way
// C3_heart_app.ino does. To look at the page on a PC without the hardware:
//   node tests/heart_app/fake_board.js      then open http://localhost:8080
const fs = require("fs"), http = require("http"), path = require("path");

const pageFile = process.env.PAGE || path.join(__dirname, "../../C3_heart_app/page.h");
const readPage = () => fs.readFileSync(pageFile, "utf8").match(/R"rawliteral\(([\s\S]*?)\)rawliteral"/)[1];

const random = n => { const x = Math.sin(n * 12.9898) * 43758.5453; return x - Math.floor(x); };   // 0..1, always the same for the same n

function makeBoard(change = {}) {
  const b = {
    boot: 1234, since: performance.now() - 60000,          // it has been on for a minute
    verdict: 2, bpm: 72, gap: 30, quality: 82, contrast: 8.4,
    mic: 1, ready: 1, clip: 0, faint: 0, level: -38.2, lost: 0, longest: 14,
    settings: { mode: 0, top: 200, hum: 1, quiet: 2, auto: 1, gain: 30 },
    rec: { state: 0, id: 0, from: 0, seconds: 0 }, recSpeed: 1, recError: "",
    net: "ok",                                             // "down": no answer, "hang": never answers
    held: null,                                            // a list collects the answers instead of sending them
    asked: [], ...change,
  };
  const now = () => Math.floor((performance.now() - b.since) / 10);
  const period = () => 6000 / b.bpm;
  const lubAt = k => Math.round(k * period() + 3 * (random(k) - 0.5));
  // Every true sound between two points: [at, kind]
  b.truth = (from, to) => {
    const out = [];
    for (let k = Math.floor(from / period()) - 1; lubAt(k) < to; k++)
      for (const [at, kind] of [[lubAt(k), 1], [lubAt(k) + b.gap, 2]]) if (at >= from && at < to) out.push([at, kind]);
    return out;
  };
  const height = p => {
    let h = 4 + 4 * random(p + 0.5);                       // background
    if (b.verdict) for (const [at, kind] of b.truth(p - 14, p + 14)) h += kind === 1 ? 74 * Math.exp(-(((p - at) / 3.2) ** 2)) : (b.verdict === 2 ? 50 : 6) * Math.exp(-(((p - at) / 2.4) ** 2));
    return h;
  };

  const live = since => {
    const n = now();
    const first = since < 0 || since > n || n - since > 1000 ? Math.max(0, n - 1000) : since;
    const last = Math.min(n, first + 250), lo = [], hi = [];
    for (let p = first; p < last; p++) { lo.push(-Math.round(height(p) * (0.7 + 0.3 * random(p)))); hi.push(Math.round(height(p) * (0.7 + 0.3 * random(-p)))); }
    const end = Math.floor(n / 50) * 50, from = Math.max(0, end - 800);          // looks twice a second
    const found = b.mic && b.ready && b.verdict, sounds = [];
    if (found) for (const [at, kind] of b.truth(from + 6, end - 2)) if (kind === 1 || b.verdict === 2)
      sounds.push([at - (kind === 1 ? 5 : 4) - from, at - from, Math.min(at + (kind === 1 ? 7 : 5), end) - from, b.verdict === 2 ? kind : 3, 100]);
    const r = b.rec;
    if (r.state === 1 && performance.now() > r.ends) r.state = 2;
    const progress = r.state === 1 ? Math.min(1, 1 - (r.ends - 300 - performance.now()) / (1000 * r.seconds / b.recSpeed)) : r.state === 2 ? 1 : 0;
    return {
      boot: b.boot, now: n, first, lo, hi,
      ready: b.ready, verdict: found ? b.verdict : 0, bpm: found ? b.bpm : 0, quality: found ? b.quality : 20, contrast: b.mic ? b.contrast : 0,
      period: found ? +period().toFixed(1) : 0, gap: found && b.verdict === 2 ? b.gap : 0, from, sounds,
      mic: b.mic, clip: b.clip, faint: b.faint, level: b.level, rms: 0.112, peak: 0.634, ...b.settings,
      rec: { state: r.state, id: r.id, progress, seconds: r.seconds }, longest: b.longest, lost: b.lost, cpu: 44,
    };
  };

  const set = q => {
    if (b.rec.state === 1) return { ok: false, error: "recording" };
    for (const k of Object.keys(b.settings)) if (q.has(k)) b.settings[k] = +q.get(k);
    return { ok: true };
  };
  const record = q => {
    if (b.recError) return { ok: false, error: b.recError };
    if (b.rec.state === 1) return { ok: false, error: "already recording" };
    const seconds = Math.min(+q.get("sec"), b.longest);
    b.rec = { state: 1, id: b.rec.id + 1, seconds, from: now() + 50, mode: b.settings.mode, ends: performance.now() + 1000 * seconds / b.recSpeed + 300 };
    return { ok: true, id: b.rec.id, seconds };
  };
  b.recSounds = () => b.verdict ? b.truth(b.rec.from, b.rec.from + 100 * b.rec.seconds).filter(s => b.verdict === 2 || s[1] === 1).map(([at, kind]) => [at - b.rec.from, b.verdict === 2 ? kind : 3]) : [];
  const info = () => b.rec.state !== 2 ? { ok: false, error: "no recording" } : {
    ok: true, id: b.rec.id, rate: 4000, seconds: b.rec.seconds, volts: 0.08, mode: b.rec.mode,
    sounds: b.recSounds().map(([at, kind]) => [Math.max(0, at - 5) * 10, at * 10, (at + 6) * 10, kind]),
  };
  const wav = () => {
    const n = b.rec.seconds * 4000, x = new Float32Array(n), out = Buffer.alloc(44 + 2 * n);
    const add = (at, f, tau, a) => { for (let i = 0; i < 9 * tau * 4000; i++) { const t = i / 4000, k = Math.round((at / 100 - tau) * 4000) + i; if (k >= 0 && k < n) x[k] += a * (t / tau) * Math.exp(1 - t / tau) * Math.sin(2 * Math.PI * f * t); } };
    for (const [at, kind] of b.recSounds()) kind === 2 ? add(at, 75, 0.014, 0.65) : add(at, 50, 0.022, 1);
    let top = 1e-6;
    for (let i = 0; i < n; i++) { x[i] += 0.02 * (random(i) - 0.5); top = Math.max(top, Math.abs(x[i])); }
    out.write("RIFF"); out.writeUInt32LE(36 + 2 * n, 4); out.write("WAVEfmt ", 8); out.writeUInt32LE(16, 16); out.writeUInt16LE(1, 20); out.writeUInt16LE(1, 22);
    out.writeUInt32LE(4000, 24); out.writeUInt32LE(8000, 28); out.writeUInt16LE(2, 32); out.writeUInt16LE(16, 34); out.write("data", 36); out.writeUInt32LE(2 * n, 40);
    for (let i = 0; i < n; i++) out.writeInt16LE(Math.round(x[i] / top * 32767), 44 + 2 * i);
    return out;
  };

  b.restart = () => { b.boot++; b.since = performance.now() - 1000; b.rec = { state: 0, id: 0, from: 0, seconds: 0 }; b.settings = { mode: 0, top: 200, hum: 1, quiet: 2, auto: 1, gain: 30 }; };

  b.server = http.createServer((req, res) => {
    const u = new URL(req.url, "http://board"), q = u.searchParams;
    if (u.pathname !== "/live") b.asked.push(req.url);
    if (b.net === "down") return req.socket.destroy();
    if (b.net === "hang") return;
    let type = "application/json", body, code = 200;
    if (u.pathname === "/") { type = "text/html; charset=utf-8"; body = readPage(); }
    else if (u.pathname === "/live") body = live(+(q.get("since") ?? -1));
    else if (u.pathname === "/set") body = set(q);
    else if (u.pathname === "/record") body = record(q);
    else if (u.pathname === "/recording.json") body = info();
    else if (u.pathname === "/recording.wav" && b.rec.state === 2) { type = "audio/wav"; body = wav(); }
    else { code = 404; type = "text/plain"; body = "Not found"; }
    if (typeof body === "object" && !Buffer.isBuffer(body)) body = JSON.stringify(body);
    const go = () => { res.writeHead(code, { "Content-Type": type, "Cache-Control": "no-store" }); res.end(body); };
    b.held && u.pathname === "/live" ? b.held.push(go) : go();
  });
  b.listen = (port = 0) => new Promise(done => b.server.listen(port, "127.0.0.1", () => { b.url = "http://localhost:" + b.server.address().port; done(b); }));
  return b;
}

module.exports = { makeBoard };
if (require.main === module) makeBoard().listen(+process.argv[2] || 8080).then(b => console.log("Pretend board at " + b.url));
