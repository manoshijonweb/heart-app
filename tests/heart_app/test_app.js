// The real page talking to the real sketch, both running on this PC (see
// app_on_pc.cpp). Takes about 30 seconds, because the heart beats in real time.
//   node tests/heart_app/test_app.js <app_on_pc program> [part of a test's name]
const http = require("http"), { spawn } = require("child_process");
const { launch, sleep } = require("./browser"), { makeBoard } = require("./fake_board");

const tests = [], only = process.argv[3] || "";
const test = (name, run) => { if (name.includes(only)) tests.push({ name, run }); };
const good = (ok, what) => { if (!ok) throw new Error(what); };
const same = (got, want, what) => good(JSON.stringify(got) === JSON.stringify(want), `${what}: got ${JSON.stringify(got)}, wanted ${JSON.stringify(want)}`);
const near = (got, want, by, what) => good(Math.abs(got - want) <= by, `${what}: got ${got}, wanted ${want} +/- ${by}`);

// Starts the sketch, and a web server that passes requests on to it
async function start(sim) {
  const child = spawn(process.argv[2], { stdio: ["pipe", "pipe", "inherit"] });
  let data = Buffer.alloc(0), wake = () => {};
  child.stdout.on("data", d => { data = Buffer.concat([data, d]); wake(); });
  const more = () => new Promise((done, fail) => { const t = setTimeout(() => fail(new Error("the sketch did not answer")), 5000); wake = () => { clearTimeout(t); done(); }; });
  let last = Promise.resolve();
  const app = {
    log: "",
    sim: s => child.stdin.write(`SIM ${s}\n`),
    dip: ms => child.stdin.write(`DIP ${ms}\n`),
    ask(path) {                                            // one at a time: gives {code, type, body}
      const mine = last.then(async () => {
        child.stdin.write(`GET ${path}\n`);
        for (;;) {
          const at = data.indexOf("@@"), end = at < 0 ? -1 : data.indexOf(10, at);
          if (end < 0) { await more(); continue; }
          const [, code, size, type] = data.toString("latin1", at, end).match(/^@@(\d+) (\d+) (.*)$/);
          while (data.length < end + 1 + +size) await more();
          app.log += data.toString("latin1", 0, at);
          const body = data.subarray(end + 1, end + 1 + +size);
          data = data.subarray(end + 1 + +size);
          return { code: +code, type, body };
        }
      });
      last = mine.catch(() => {});
      return mine;
    },
    json: async path => JSON.parse((await app.ask(path)).body.toString()),
    async stop() { child.stdin.end(); server.closeAllConnections(); server.close(); await new Promise(r => { child.once("exit", r); setTimeout(() => { child.kill(); r(); }, 2000); }); },
  };
  const server = http.createServer(async (req, res) => {
    try { const a = await app.ask(req.url); res.writeHead(a.code, { "Content-Type": a.type }); res.end(a.body); }
    catch { res.destroy(); }
  });
  await new Promise(r => server.listen(0, "127.0.0.1", r));
  app.url = "http://localhost:" + server.address().port;
  if (sim) app.sim(sim);
  return app;
}

// When the made-up heart's sounds are loudest, in points of 10 ms. The sound
// takes about 0.02 s to get through the filters.
const DELAY = 2, truth = (bpm, from, to) => {
  const out = [], beat = 6000 / bpm, gap = 44.6 - 0.21 * bpm;
  for (let k = Math.floor(from / beat) - 1; k * beat < to; k++)
    for (const [at, kind] of [[k * beat + 2.2 + DELAY, 1], [k * beat + 2.2 + gap + DELAY, 2]]) if (at >= from && at < to) out.push([at, kind]);
  return out;
};

for (const bpm of [72, 110]) test(`a heart at ${bpm} is found and marked`, async ({ start, open }) => {
  const app = await start(`${bpm} 300 40 1`), p = await open(app);
  good(await p.until(`$("verdict").textContent === "Heartbeat found"`, 14000), "verdict is " + await p.text("verdict"));
  await sleep(4000);
  near(+await p.text("bpm"), bpm, 1, "rate");
  same(await p.eval(`document.querySelectorAll(".checks .yes").length`), 3, "all three reasons");
  const [marks, last] = await p.eval(`[sounds.map(s => [s.at, s.kind]), sounds[sounds.length - 1].at]`);
  const want = truth(bpm, last - 600, last + 1);
  const got = marks.filter(m => m[0] >= last - 600);
  for (const [at, kind] of want) good(got.some(m => m[1] === kind && Math.abs(m[0] - at) <= 4), `${kind === 1 ? "lub" : "dub"} at ${at.toFixed(0)} is marked: ${JSON.stringify(got)}`);
  near(got.length, want.length, 1, "nothing else is marked");
  // The trace is tall where the marks are, and low between beats
  const height = `p => highs[p % KEEP] - lows[p % KEEP]`;
  const [tall, low] = await p.eval(`(() => { const h = ${height}, top = (a, b) => { let m = 0; for (let i = a; i <= b; i++) m = Math.max(m, h(i)); return m; };
    const l = sounds.filter(s => s.kind === 1 && s.at > next - 600 && s.at < next - 90); return [Math.min(...l.map(s => top(s.at - 3, s.at + 3))), Math.max(...l.map(s => top(s.at + ${Math.round(6000 / bpm) - 12}, s.at + ${Math.round(6000 / bpm) - 8})))]; })()`);
  good(tall > 3 * low, `marks sit on the sounds: ${tall} at a lub, ${low} just before the next`);

  if (bpm !== 72) return;
  // Record it
  await p.click("#tab-record");
  await p.eval(`document.querySelector('[name=sec][value="5"]').click()`);
  await p.click("#recBtn");
  good(await p.until(`/Stay still for/.test($("recStatus").textContent)`), "recording: " + await p.text("recStatus"));
  same((await app.json("/set?mode=1")).ok, false, "settings are refused meanwhile");
  same((await app.json("/record?sec=5")).ok, false, "and so is a second recording");
  good(await p.until(`!$("playback").hidden`, 12000), "loaded: " + await p.text("recStatus"));
  near(await p.eval(`clip.seconds`), 5, 0.1, "length");
  const rec = await p.eval(`clip.sounds.map(s => [Math.round(s.at), s.kind])`), lubs = rec.filter(s => s[1] === 1).map(s => s[0]), dubs = rec.filter(s => s[1] === 2).map(s => s[0]);
  near(lubs.length, 6, 1, "lubs in the recording: " + JSON.stringify(rec)); near(dubs.length, 6, 1, "dubs in the recording: " + JSON.stringify(rec));
  for (let i = 1; i < lubs.length; i++) near(lubs[i] - lubs[i - 1], 6000 / bpm, 5, "beat to beat in the recording");
  const [loud, quiet] = await p.eval(`(() => { const top = at => { let m = 0; for (let i = Math.max(0, at - 3); i <= at + 3 && i < clip.hi.length; i++) m = Math.max(m, clip.hi[i], -clip.lo[i]); return m; };
    const l = clip.sounds.filter(s => s.kind === 1 && s.at > 25).map(s => Math.round(s.at)); return [Math.min(...l.map(top)), Math.max(...l.map(at => top(at - 14)))]; })()`);
  good(loud > 3 * quiet, `the marks sit on the recorded sounds: ${loud} at a lub, ${quiet} before it`);
  near(await p.eval(`(async () => { const b = await (await fetch(player.src)).arrayBuffer(); return new DataView(b).getUint32(40, true) / 32000; })()`), 5, 0.1, "length of the sound to play, in s");
});

test("noise only", async ({ start, open }) => {
  const app = await start("0 0 60 1"), p = await open(app);
  good(await p.until(`$("verdict").textContent === "No heartbeat yet"`, 9000), "verdict is " + await p.text("verdict"));
  for (let i = 0; i < 24; i++) { same(await p.text("bpm"), "--", "no rate"); await sleep(500); }
  same(await p.eval(`sounds.length`), 0, "no marks");
});

test("mic unplugged and plugged in again", async ({ start, open }) => {
  const app = await start("72 300 40 0"), p = await open(app);
  good(await p.until(`$("verdict").textContent === "Microphone not detected"`), "verdict is " + await p.text("verdict"));
  app.sim("72 300 40 1");
  good(await p.until(`$("verdict").textContent === "Heartbeat found"`, 16000), "after plugging in: " + await p.text("verdict"));
});

test("what the board answers", async ({ start }) => {
  const app = await start("72 300 40 1");
  await sleep(1500);
  const a = await app.ask("/");
  good(a.code === 200 && a.type.startsWith("text/html") && a.body.toString().trimEnd().endsWith("</html>"), "the whole page");
  same((await app.ask("/nothing")).code, 404, "unknown address");
  same((await app.ask("/recording.wav")).code, 404, "no recording yet");
  same((await app.json("/recording.json")).ok, false, "no recording yet");

  const d = await app.json("/live"), made = makeBoard();
  await made.listen();
  const pretend = await (await fetch(made.url + "/live?since=-1")).json();
  made.server.closeAllConnections(); made.server.close();
  same(Object.keys(d).sort(), Object.keys(pretend).sort(), "the pretend board gives the same fields");
  same(Object.keys(d.rec).sort(), Object.keys(pretend.rec).sort(), "also about the recording");
  same([d.mode, d.top, d.hum, d.quiet, d.auto], [0, 200, 1, 2, 1], "starting settings");
  same(d.lo.length, d.hi.length, "as many lows as highs");

  const now = (await app.json("/live?since=0")).now;
  same((await app.json("/live?since=" + (now + 100000))).first, 0, "a page from before a restart starts again");
  good((await app.json("/live?since=" + (now - 5))).lo.length < 60, "only what is new");

  await app.ask("/set?mode=9&gain=999&top=123&quiet=-4");
  let s = await app.json("/live");
  same([s.mode, s.top, s.quiet], [2, 200, 0], "values out of range are limited");
  await app.ask("/set?auto=0&gain=17&mode=0&top=400&hum=0");
  await sleep(100);
  s = await app.json("/live");
  same([s.mode, s.top, s.hum, s.auto, s.gain], [0, 400, 0, 0, 17], "settings");

  const r = await app.json("/record?sec=99");
  good(r.ok && r.seconds >= 12 && Math.abs(r.seconds - s.longest) <= 0.1, "a long recording is cut to what fits: " + JSON.stringify(r) + ", longest " + s.longest);
});

test("a short dip in memory does not cut a recording short", async ({ start }) => {
  const app = await start("72 300 40 1");
  await sleep(500);
  const { longest } = await app.json("/live");
  app.dip(400);
  same((await app.json("/live")).longest, longest, "the longest on offer");
  near((await app.json("/record?sec=10")).seconds, 10, 0.1, "seconds recorded");
});

test("lasting low memory gives a shorter recording", async ({ start }) => {
  const app = await start("72 300 40 1");
  await sleep(500);
  const { longest } = await app.json("/live");
  app.dip(20000);
  await sleep(3500);
  const now = (await app.json("/live")).longest;
  good(now >= 4 && now < longest, `the longest on offer went from ${longest} to ${now}`);
  near((await app.json("/record?sec=10")).seconds, now, 0.1, "seconds recorded");
});

test("the longest answer still fits", async ({ start }) => {
  const app = await start("170 500 40 1");                 // as many beats as possible, tall trace
  await sleep(9000);
  for (let i = 0; i < 6; i++) {
    const a = await app.ask("/live?since=-1");
    const d = JSON.parse(a.body.toString());
    good(a.body.length < 5000, "room to spare: " + a.body.length);
    if (i === 5) good(d.sounds.length > 20, "sounds: " + d.sounds.length);
    await sleep(500);
  }
});

(async () => {
  const browser = await launch();
  let failed = 0;
  const one = async t => {
    const close = [];
    try {
      const tools = { start: async s => { const a = await start(s); close.push(() => a.stop()); return a; }, open: async a => { const p = await browser.open(a.url); close.unshift(() => p.close()); tools.pages.push(p); return p; }, pages: [] };
      await t.run(tools);
      for (const p of tools.pages) same(p.errors, [], "errors in the page");
    } catch (e) { failed++; console.log(`FAIL ${t.name}\n       ${e.message}`); }
    for (const c of close) await c();
  };
  await Promise.all(tests.map(one));
  await browser.close();
  console.log(failed ? `${failed} of ${tests.length} app tests failed` : `all ${tests.length} app tests passed`);
  process.exit(failed ? 1 : 0);
})();
