// Tests the web app: the real page from page.h, in a real (hidden) browser,
// talking to a pretend board.
//   node tests/heart_app/test_page.js              all tests
//   node tests/heart_app/test_page.js recording    only tests with "recording" in the name
const { launch, sleep } = require("./browser"), { makeBoard } = require("./fake_board");

const tests = [], only = process.argv[2] || "";
const test = (name, run, timed) => { if (name.includes(only)) tests.push({ name, run, timed }); };        // timed: not next to the others, a busy PC makes it late
const same = (got, want, what) => { if (JSON.stringify(got) !== JSON.stringify(want)) throw new Error(`${what}: got ${JSON.stringify(got)}, wanted ${JSON.stringify(want)}`); };
const good = (ok, what) => { if (!ok) throw new Error(what); };
const says = (got, pattern, what) => good(pattern.test(got), `${what}: "${got}" should match ${pattern}`);
const near = (got, want, by, what) => good(Math.abs(got - want) <= by, `${what}: got ${got}, wanted ${want} +/- ${by}`);

const FOUND = `$("verdict").textContent === "Heartbeat found"`;
const LOADED = `next - first > 950 && next > live.now - 60`;      // a new page gets the last 10 s, in a few answers

// ---------------- The verdict ----------------

test("a heartbeat is found", async ({ open }) => {
  const p = await open({});
  good(await p.until(FOUND), "verdict is " + await p.text("verdict"));
  same(await p.text("bpm"), "72", "rate");
  same(await p.text("linkText"), "Connected", "connection");
  same(await p.eval(`["loud", "steady", "two"].map(i => $(i).classList.contains("yes"))`), [true, true, true], "the three reasons");
  same([await p.text("loudVal"), await p.text("steadyVal"), await p.text("twoVal")], ["8.4 times", "every 0.83 s", "0.30 s apart"], "the reasons' numbers");
  same(await p.eval(`["lub", "dub"].map(i => $(i).classList.contains("off"))`), [false, false], "lub and dub are lit");
});

test("a steady beat without a second sound is not called a heartbeat", async ({ open }) => {
  const p = await open({ verdict: 1 });
  good(await p.until(`$("verdict").textContent === "Steady beat"`), "verdict is " + await p.text("verdict"));
  says(await p.text("tip"), /may not be a heart/, "tip");
  same(await p.text("bpm"), "72", "rate");
  same(await p.eval(`["loud", "steady", "two"].map(i => $(i).classList.contains("yes"))`), [true, true, false], "reasons");
  same(await p.eval(`[$("lub").textContent, $("dub").classList.contains("off")]`), ["beat", true], "only one disc, named beat");
});

test("noise only", async ({ open }) => {
  const p = await open({ verdict: 0, contrast: 1.3 });
  good(await p.until(`$("verdict").textContent === "No heartbeat yet"`), "verdict is " + await p.text("verdict"));
  same(await p.text("bpm"), "--", "no rate");
  same(await p.eval(`document.querySelectorAll(".checks .yes").length`), 0, "no reasons");
  same(await p.text("loudVal"), "1.3 times", "loudness");
  const top = `strip.getBoundingClientRect().top`, before = await p.eval(top);
  p.board.verdict = 2;
  await p.until(FOUND);
  same(await p.eval(top), before, "the trace does not jump when the words change");
});

test("problems are named, with what to do", async ({ open }) => {
  const p = await open({ ready: 0 }), b = p.board;
  good(await p.until(`$("verdict").textContent === "Listening"`), "listening: " + await p.text("verdict"));
  b.ready = 1; b.mic = 0;
  good(await p.until(`$("verdict").textContent === "Microphone not detected"`), "mic: " + await p.text("verdict"));
  says(await p.text("tip"), /OUT to GPIO 4/, "wiring");
  same(await p.text("bpm"), "--", "no rate without a mic");
  b.mic = 1; b.clip = 1;
  good(await p.until(`/Too loud/.test($("tip").textContent) && /GAIN pin/.test($("tip").textContent)`), "clipping: " + await p.text("tip"));
  good(await p.until(`/Too loud/.test($("meterText").textContent)`), "meter: " + await p.text("meterText"));
  b.clip = 0; b.faint = 1; b.verdict = 0;
  good(await p.until(`/Check the seal/.test($("tip").textContent)`), "faint: " + await p.text("tip"));
  b.lost = 3;
  good(await p.until(`/lost 3 times/.test($("lost").textContent)`), "lost sound: " + await p.text("lost"));
});

// ---------------- The connection ----------------

test("connection lost, and back again", async ({ open }) => {
  const p = await open({});
  for (const how of ["down", "hang"]) {
    good(await p.until(FOUND), how + ": found first");
    p.board.net = how;
    good(await p.until(`$("verdict").textContent === "Not connected"`, 9000), how + ": still shows " + await p.text("verdict"));
    same([await p.text("bpm"), await p.text("linkText")], ["--", "Not connected"], how + ": an old rate must not stay on screen");
    p.board.net = "ok";
  }
  good(await p.until(FOUND), "comes back");
});

test("the board restarts while paused", async ({ open }) => {
  const p = await open({});
  await p.until(FOUND);
  await p.click("#pause");
  same(await p.text("pause"), "Back to live", "paused");
  p.board.restart();
  good(await p.until(`boot === ${p.board.boot} && next > 50`), "follows the new start");
  same(await p.text("pause"), "Pause", "not paused any more");
  good(await p.until(`sounds.length > 3 && sounds.every(s => s.at < next)`), "marks belong to the new start");
});

test("back from a long sleep", async ({ open }) => {
  const p = await open({});
  await p.until(FOUND);
  p.board.net = "down";
  await sleep(300);
  p.board.since -= 60000;                                  // a minute goes by
  p.board.net = "ok";
  good(await p.until(`next > ${Math.floor((performance.now() - p.board.since) / 10)}`), "caught up");
  good(await p.until(`next - first < 1500 && sounds.every(s => s.at >= first - 20)`), "nothing left over from before");
});

// ---------------- The trace ----------------

// Reads the colour of the trace at given moments, a quarter of the way up, where only a heart sound reaches
const COLOURS = `(points) => { const c = strip.getContext("2d"), W = strip.width, H = strip.height, want = { lub: color.lub, dub: color.dub };
  const rgb = h => [1, 3, 5].map(i => parseInt(h.slice(i, i + 2), 16)), dist = (a, b) => Math.hypot(...a.map((v, i) => v - b[i]));
  return points.map(p => { const x = Math.round((p - frozen + span) / span * W), y = Math.round((strip.clientHeight / 2 + 6 - 25 * (strip.clientHeight - 48) / 200) * W / strip.clientWidth), d = [...c.getImageData(x, y, 1, 1).data].slice(0, 3);
    return dist(d, rgb(want.lub)) < 40 ? "lub" : dist(d, rgb(want.dub)) < 40 ? "dub" : "other"; }); }`;

test("the trace shows lub in red, dub in blue and noise in grey", async ({ open }) => {
  for (const dark of [false, true]) {
    const p = await open({}, { dark });
    await p.until(LOADED);
    await p.eval(`setFrozen(next - 60)`);
    await p.frames();
    const [from, to] = await p.eval(`[frozen - span, frozen]`), truth = p.board.truth(from + 15, to - 45);
    good(truth.length > 10, "enough beats on screen");
    same(await p.eval(`(${COLOURS})(${JSON.stringify(truth.map(s => s[0]))})`), truth.map(s => s[1] === 1 ? "lub" : "dub"), "colour at each sound");
    const beside = truth.flatMap(s => [s[0] - 9, s[0] + 9]);
    good((await p.eval(`(${COLOURS})(${JSON.stringify(beside)})`)).every(c => c === "other"), "no heart colour just before or after a sound");
    same(await p.eval(`sounds.filter(s => s.at >= ${from + 15} && s.at < ${to - 45}).map(s => [s.at, s.kind])`), truth, "marks");
  }
});

test("the trace keeps up with the board", async ({ open }) => {
  const p = await open({});
  good(await p.until(LOADED), "starts with all the sound the board still has");
  const lag = [];
  for (let i = 0; i < 25; i++) { const [clock, edge] = await p.eval(`[performance.timeOrigin + performance.now(), rightEdge(performance.now())]`); lag.push((clock - performance.timeOrigin - p.board.since) / 10 - edge); await sleep(60); }
  good(Math.max(...lag) < 75 && Math.min(...lag) > 25, "about half a second behind: " + lag.map(Math.round));
  good(Math.max(...lag) - Math.min(...lag) < 15, "moves smoothly: " + lag.map(Math.round));
}, true);

test("tap a beat to measure it", async ({ open }) => {
  const p = await open({}), b = p.board;
  await p.until(LOADED);
  await p.eval(`setFrozen(next - 100)`);
  const box = await p.where("#strip"), [from, span] = await p.eval(`[frozen - span, span]`);
  const tapAt = async at => { await p.touch([{ x: box.left + (at - from) * box.width / span, y: box.y }]); return p.text("detail"); };
  const lub = b.truth(from + 60, from + 300).find(s => s[1] === 1)[0], next = b.truth(lub + 40, lub + 200).find(s => s[1] === 1)[0];
  says(await tapAt(lub), new RegExp(`^This is a lub\\. Its dub follows 0\\.30 s later\\. The next beat comes after 0\\.8\\d s, which is ${Math.round(6000 / (next - lub))} BPM\\.$`), "a lub");
  says(await tapAt(lub + b.gap), /^This is a dub, 0\.30 s after its lub\. The next lub comes after a longer rest of 0\.5\d s\.$/, "a dub");
  says(await tapAt(lub + b.gap + 25), /background noise, not a heart sound/, "between beats");
  same(await p.text("pause"), "Back to live", "stays still while you read");
  await p.click("#pause");
  same([await p.text("pause"), await p.eval(`frozen`)], ["Pause", null], "live again");
  await p.click("#strip");
  same(await p.text("pause"), "Back to live", "tapping the live trace holds it still");
});

test("drag to look back", async ({ open }) => {
  const p = await open({});
  await p.until(LOADED);
  const { x, y } = await p.where("#strip"), edge = await p.eval(`rightEdge(performance.now())`);
  await p.touch([{ x: x - 80, y }, { x: x - 40, y }, { x, y }, { x: x + 78, y }]);
  const back = await p.eval(`frozen`), room = await p.eval(`first + span`);
  good(back !== null && back < edge && back >= room - 1, `moved back to ${back}, from ${edge}`);
  await sleep(500);
  same(await p.eval(`frozen`), back, "stays there");
  await p.touch([{ x: x + 150, y }, { x, y }, { x: x - 150, y }]);
  good(await p.eval(`frozen <= next`), "never past the newest sound");
});

test("the trace works with a keyboard", async ({ open }) => {
  const p = await open({});
  await p.until(LOADED);
  await p.eval(`strip.focus()`);
  await p.key(" ");
  same(await p.text("pause"), "Back to live", "space pauses");
  await p.key("ArrowLeft");
  const a = await p.eval(`picked.at`);
  says(await p.text("detail"), /^This is a (lub|dub)/, "arrow picks a beat");
  await p.key("ArrowLeft");
  good(await p.eval(`picked.at`) < a, "and steps back");
  for (let i = 0; i < 12; i++) await p.key("ArrowLeft");
  good(await p.eval(`picked.at >= frozen - span && picked.at <= frozen`), "the picked beat stays in view");
  await p.key(" ");
  same(await p.text("pause"), "Pause", "space goes back to live");
});

test("zoom", async ({ open }) => {
  const p = await open({});
  await p.until(LOADED);
  for (const s of [3, 12, 6]) { await p.eval(`document.querySelector('[name=span][value="${s}"]').click()`); same(await p.eval(`span`), s * 100, s + " s"); }
});

test("lub and dub light up once per beat", async ({ open }) => {
  const p = await open({});
  await p.until(LOADED);
  await sleep(1000);                                       // the first flash can be late while the page is still loading
  await p.eval(`window.hits = { lub: [], dub: [] }; for (const id of ["lub", "dub"]) $(id).addEventListener("animationstart", () => hits[id].push((performance.now() - zero) / 10))`);
  const from = Math.floor((performance.now() - p.board.since) / 10);
  await sleep(7000);
  const hits = await p.eval(`hits`), truth = p.board.truth(from, from + 700);
  for (const [id, kind] of [["lub", 1], ["dub", 2]]) {
    const want = truth.filter(s => s[1] === kind).map(s => s[0]);
    near(hits[id].length, want.length, 1, id + " count");
    const late = hits[id].map(h => Math.min(...p.board.truth(h - 90, h + 90).filter(s => s[1] === kind).map(s => Math.abs(s[0] - h)))).sort((a, b) => a - b);
    good(late[late.length >> 1] < 10 && late[late.length - 1] < 20, id + " in time with the heart, in 10 ms: " + late.map(Math.round));
  }
}, true);

// ---------------- Checking against a pulse ----------------

test("tap along with your pulse", async ({ open }) => {
  const p = await open({});
  await p.until(FOUND);
  const tapAt = async bpm => { await p.eval(`taps = []; for (let i = 0; i < 6; i++) tap(1000 + i * 60000 / ${bpm})`); return [await p.text("padBig"), await p.text("padSmall")]; };
  let [big, small] = await tapAt(74);
  same(big, "Your pulse is 74 BPM", "pulse"); says(small, /72.*match, so this is your heartbeat/, "match");
  [, small] = await tapAt(36); says(small, /twice as fast/, "double");
  [, small] = await tapAt(144); says(small, /half as fast/, "half");
  [, small] = await tapAt(100); says(small, /don't match/, "different");
  p.board.verdict = 0; await p.until(`!live.verdict`);
  [, small] = await tapAt(74); says(small, /no heartbeat in the sound/, "nothing to compare with");
  // Real touches
  await p.eval(`taps = []`);
  const pad = await p.where("#pad");
  await p.eval(`window.downs = []; $("pad").addEventListener("pointerdown", e => downs.push(e.timeStamp))`);
  for (let i = 0; i < 5; i++) { await p.touch([pad]); if (i === 1) same(await p.text("padSmall"), "3 more taps", "counts down"); if (i < 4) await sleep(500); }
  const gaps = (await p.eval(`downs`)).map((t, i, a) => t - a[i - 1]).slice(1).sort((x, y) => x - y);
  near(+(await p.text("padBig")).match(/(\d+) BPM/)[1], 60000 / gaps[2], 6, "rate of real touches");
});

test("heart rate history", async ({ open }) => {
  const p = await open({});
  await p.until(FOUND);
  await p.eval(`trend = []; for (let i = 0; i < 40; i++) trend.push({ t: performance.now() - (40 - i) * 2500, bpm: 60 + i }); addTrend(performance.now())`);
  same([await p.text("trendMin"), await p.text("trendAvg"), await p.text("trendMax")], ["60", "79", "99"], "lowest, average, highest");
  const box = await p.where("#trend");
  await p.touch([{ x: box.left + 46, y: box.y }]);
  await p.eval(`readTrend({ clientX: $("trend").getBoundingClientRect().left + 46 })`);
  says(await p.text("trendNote"), /^6[0-2] BPM, 2 min ago$/, "reads a value");
  await p.click("#trendMore summary");
  good(await p.until(`$("trendRows").children.length > 5 && $("trendRows").children.length <= 14`), "table rows");
  same(await p.eval(`$("trendRows").children[0].children[1].textContent`), "72", "newest first");
});

// ---------------- Recording ----------------

const volume = v => `$("volume").value = "${v}"; $("volume").dispatchEvent(new Event("change", { bubbles: true }))`;
const press = (name, v) => `document.querySelector('[name=${name}][value="${v}"]').click()`;
// Strength of one frequency in the sound the player holds
const TONE = `async (from, to, hz) => { const b = await (await fetch(player.src)).arrayBuffer(), h = new DataView(b), x = new Int16Array(b, 44), fs = h.getUint32(24, true);
  let re = 0, im = 0, n = 0, top = 0; for (let i = Math.round(from * fs); i < to * fs; i++, n++) { re += x[i] * Math.cos(2 * Math.PI * hz * i / fs); im += x[i] * Math.sin(2 * Math.PI * hz * i / fs); top = Math.max(top, Math.abs(x[i])); }
  return { rate: fs, samples: x.length, size: h.getUint32(40, true), bits: h.getUint16(34, true), tone: 2 * Math.hypot(re, im) / n / 32767, top: top / 32767 }; }`;

test("recording and playing", async ({ open }) => {
  const p = await open({ recSpeed: 4 }), b = p.board;
  await p.until(FOUND);
  await p.click("#tab-record");
  same(await p.text("longest"), "14 s", "longest recording on offer");
  await p.click("#recBtn");
  good(await p.until(`/Stay still for \\d+ s/.test($("recStatus").textContent)`), "progress: " + await p.text("recStatus"));
  same(b.asked.filter(u => /record\?/.test(u)), ["/record?sec=10"], "10 seconds unless you choose");
  good(await p.eval(`$("recBtn").disabled && $("controls").disabled`), "settings wait while recording");
  good(await p.until(`!$("playback").hidden`), "loads by itself: " + await p.text("recStatus"));
  same(await p.text("recStatus"), "Recorded 10 s.", "done");
  same(await p.eval(`clip.sounds.map(s => [Math.round(s.at), s.kind])`), b.recSounds(), "lub and dub marks");

  const w = await p.eval(`(${TONE})(0, 10, 50)`);
  same([w.rate, w.samples, w.size, w.bits], [16000, 160000, 320000, 16], "a normal WAV file");
  near(w.top, 0.7, 0.12, "automatic volume makes it loud but not distorted");
  same(await p.eval(`$("download").download + " " + $("download").href.startsWith("blob:")`), "heartbeat.wav true", "download");

  await p.click("#play");
  good(await p.until(`!player.paused && $("play").textContent === "Pause" && player.currentTime > 0.2`), "plays");
  await p.click("#play");
  good(await p.until(`player.paused && $("play").textContent === "Play"`), "pauses");
  const c = await p.where("#clip");
  await p.touch([{ x: c.left + c.width / 2, y: c.y }]);
  near(await p.eval(`player.currentTime`), 5, 0.1, "touch the trace to jump");
  same(await p.text("clock"), "0:05 / 0:10", "clock");
  await p.eval(press("speed", "0.5"));
  same(await p.eval(`player.playbackRate`), 0.5, "half speed");
  same(await p.eval(`Math.round(player.currentTime)`), 5, "stays at the same place");

  // Changing the volume or the version needs no new download
  const before = b.asked.length;
  await p.eval(volume(1)); const one = await p.eval(`(${TONE})(0, 10, 50)`);
  await p.eval(volume(8)); const eight = await p.eval(`(${TONE})(0, 10, 50)`);
  near(eight.top / one.top, 8, 0.4, "8x is 8 times louder");
  await p.eval(volume(16));
  await p.eval(press("out", 1));
  const at = b.recSounds().find(x => x[1] === 1 && x[0] > 20)[0] / 100, s = await p.eval(`(async () => [await (${TONE})(${at - 0.05}, ${at + 0.15}, 50), await (${TONE})(${at - 0.05}, ${at + 0.15}, 350), await (${TONE})(${at - 0.05}, ${at + 0.15}, 450)].map(x => x.tone))()`);
  good(s[0] < 0.15 * Math.min(s[1], s[2]), "phone speaker version moves the sound up to around 400 Hz: " + s);
  says(await p.text("playNote"), /pitch is raised/, "and says so");
  same(b.asked.length, before, "nothing downloaded again");
});

test("a second recording replaces the first", async ({ open }) => {
  const p = await open({ recSpeed: 10 });
  await p.until(FOUND);
  await p.click("#tab-record");
  await p.click("#recBtn");
  good(await p.until(`clipId === 1`), "first");
  await p.eval(press("sec", 5));
  await p.click("#recBtn");
  good(await p.until(`clipId === 2`), "second");
  same(await p.eval(`clip.seconds`), 5, "length");
});

test("a length is always chosen, even when the longest one goes away", async ({ open }) => {
  const p = await open({});
  good(await p.until(`!$("longestBox").hidden`), "the longest is on offer");
  await p.eval(press("sec", 20));
  p.board.longest = 8;
  good(await p.until(`$("longestBox").hidden`), "the longest goes away");
  same(await p.eval(`chosen("sec")`), 10, "chosen length");
});

test("a page opened later shows the recording", async ({ open }) => {
  const p = await open({ rec: { state: 2, id: 7, seconds: 5, from: 3000, mode: 0 } });
  good(await p.until(`!$("playback").hidden && clip.seconds === 5`), "loaded");
});

test("recording lungs", async ({ open }) => {
  const p = await open({ rec: { state: 2, id: 3, seconds: 5, from: 3000, mode: 1 } });
  await p.until(`!$("playback").hidden`);
  good(await p.eval(`$("versions").hidden`), "breathing is high enough for a phone speaker, so there is one version");
});

test("recording that cannot start says why", async ({ open }) => {
  const p = await open({ recError: "not enough memory" });
  await p.until(FOUND);
  await p.click("#tab-record");
  await p.click("#recBtn");
  good(await p.until(`$("recStatus").textContent === "Could not record: not enough memory."`), await p.text("recStatus"));
  good(await p.until(`!$("recBtn").disabled`), "you can try again");
});

// ---------------- Settings ----------------

test("every setting reaches the board", async ({ open }) => {
  const p = await open({}), b = p.board;
  await p.until(FOUND);
  await p.click("#tab-sound");
  const press2 = async (code, want) => { await p.eval(code); good(await p.until(`true`) && await until(() => Object.entries(want).every(([k, v]) => b.settings[k] === v)), `${code} -> ${JSON.stringify(b.settings)}`); };
  await press2(press("top", 100), { top: 100 });
  await press2(press("top", 400), { top: 400 });
  await press2(press("quiet", 3), { quiet: 3 });
  await press2(press("quiet", 0), { quiet: 0 });
  await press2(`$("hum").click()`, { hum: 0 });
  await press2(`$("gain").value = 45; for (const e of ["input", "change"]) $("gain").dispatchEvent(new Event(e, { bubbles: true }))`, { auto: 0, gain: 45 });
  await press2(`$("auto").click()`, { auto: 1 });
  await press2(press("mode", 1), { mode: 1 });
  good(await p.eval(`$("tops").hidden`), "the 100, 200 and 400 Hz choices are for the heart only");
  await press2(press("mode", 2), { mode: 2 });
  await press2(press("mode", 0), { mode: 0, top: 400, quiet: 0, hum: 0 });
  good(!await p.eval(`$("tops").hidden`), "back for the heart");
});

test("two phones show the same settings", async ({ open }) => {
  const a = await open({}), c = await open(a.board);
  await a.until(FOUND); await c.until(FOUND);
  await a.eval(press("mode", 1));
  good(await c.until(`chosen("mode") === 1`), "the second phone follows the mode");
  await c.eval(`$("gain").value = 45; for (const e of ["input", "change"]) $("gain").dispatchEvent(new Event(e, { bubbles: true }))`);
  good(await a.until(`$("gain").value === "45" && !$("auto").checked && $("gainText").textContent === "Gain 45 dB"`), "the first phone follows the gain");
  same([a.board.settings.mode, a.board.settings.gain, a.board.settings.auto], [1, 45, 0], "neither undoes the other");
  // One records: the other cannot change settings
  a.board.rec = { state: 1, id: 1, seconds: 5, from: 0, mode: 1, ends: performance.now() + 2500 };
  await sleep(500);
  await a.eval(press("mode", 2));
  await sleep(700);
  same([a.board.settings.mode, await a.eval(`chosen("mode")`)], [1, 1], "a refused change goes back");
});

test("an old answer does not undo a tap", async ({ open }) => {
  const p = await open({}), b = p.board;
  await p.until(FOUND);
  b.held = [];
  good(await until(() => b.held.length > 0), "an answer is on its way");
  await p.eval(press("mode", 1));
  await until(() => b.settings.mode === 1);
  await sleep(100);
  const old = b.held; b.held = null; old.forEach(go => go());
  for (let i = 0; i < 12; i++) { same(await p.eval(`chosen("mode")`), 1, "the choice stays"); await sleep(30); }
});

// ---------------- Looks ----------------

test("fits every screen", async ({ open }) => {
  const p = await open({ rec: { state: 2, id: 1, seconds: 10, from: 3000, mode: 0 } });
  await p.until(`${FOUND} && !$("playback").hidden`);
  for (const [w, h] of [[320, 568], [360, 740], [390, 844], [768, 1024], [1280, 800]]) {
    await p.size(w, h);
    await sleep(150);
    for (const tab of ["beat", "record", "sound"]) {
      await p.eval(`openTab("${tab}")`);
      const wide = await p.eval(`[...document.querySelectorAll("body *")].filter(e => e.getClientRects().length && e.getBoundingClientRect().right > innerWidth + 1).map(e => e.id || e.className || e.tagName)`);
      same(wide, [], `nothing sticks out on ${tab} at ${w} px`);
      const cut = await p.eval(`[...document.querySelectorAll("button, .choice span, h2, h3, dd, .row, .checks li")].filter(e => e.getClientRects().length && e.scrollWidth > e.clientWidth + 1).map(e => e.textContent.trim().slice(0, 30))`);
      same(cut, [], `no text is cut off on ${tab} at ${w} px`);
      const small = await p.eval(`[...document.querySelectorAll("button, .choice label, select, input[type=range], input[type=checkbox], summary, a")].filter(e => { const r = e.getBoundingClientRect(); return e.getClientRects().length && (r.height < 24 || r.width < 24); }).map(e => (e.id || e.textContent.trim()) + " " + Math.round(e.getBoundingClientRect().height))`);
      same(small, [], `everything is big enough to touch on ${tab} at ${w} px`);
    }
  }
});

test("tabs work with a keyboard", async ({ open }) => {
  const p = await open({});
  await p.eval(`$("tab-beat").focus()`);
  await p.key("ArrowRight");
  same(await p.eval(`[$("record").hidden, $("beat").hidden, document.activeElement.id, $("tab-record").getAttribute("aria-selected")]`), [false, true, "tab-record", "true"], "right arrow");
  await p.key("ArrowLeft"); await p.key("ArrowLeft");
  same(await p.eval(`document.activeElement.id`), "tab-sound", "goes round");
});

test("on a small phone, each section opens where you can see it", async ({ open }) => {
  const p = await open({}, { width: 360, height: 600 });
  await p.until(LOADED);
  const seen = css => p.eval(`(() => { const r = document.querySelector(${JSON.stringify(css)}).getBoundingClientRect(), nav = document.querySelector("nav").getBoundingClientRect().top; return r.top >= 0 && r.bottom <= nav; })()`);
  for (const [tab, css] of [["record", "#recBtn"], ["sound", "[aria-label='Listen to']"]]) {
    await p.eval(`scrollTo(0, 400)`);
    await p.click("#tab-" + tab);
    good(await seen(css), css + " is on screen");
    good(await seen("#strip"), "with the live trace");
    same(await p.eval(`$("pause").getClientRects().length`), 0, "no room for the pause button");
    const { x, y } = await p.where("#strip");
    await p.touch([{ x, y }]);
    good(await p.eval(`frozen !== null && $("pause").getClientRects().length > 0`), "unless the trace is paused");
    await p.click("#pause");
  }
  p.board.mic = 0;
  good(await p.until(`$("tip").getClientRects().length > 0 && /OUT to GPIO 4/.test($("tip").textContent)`), "problems show in every section");
  p.board.mic = 1;
  await p.click("#tab-beat");
  good(await seen("#bpm"), "the heart rate is back");
});

// ---------------- Running them ----------------

async function until(ok, ms = 4000) { for (const end = Date.now() + ms; Date.now() < end; await sleep(20)) if (ok()) return true; return false; }

(async () => {
  const browser = await launch();
  let failed = 0;
  const one = async t => {
    const pages = [], boards = [];
    const open = async (board, options) => {
      if (!board.server) { board = await makeBoard(board).listen(); boards.push(board); }
      const p = await browser.open(board.url, options);
      p.board = board; pages.push(p);
      return p;
    };
    const t0 = Date.now();
    try {
      await t.run({ open });
      for (const p of pages) same(p.errors, [], "errors in the page");
      if (only) console.log(`ok   ${t.name} (${Date.now() - t0} ms)`);
    } catch (e) { failed++; console.log(`FAIL ${t.name}\n       ${e.message}`); }
    for (const p of pages) await p.close();
    for (const b of boards) { b.server.closeAllConnections(); b.server.close(); }
  };
  const queue = tests.filter(t => !t.timed);
  await Promise.all(Array.from({ length: 6 }, async () => { while (queue.length) await one(queue.shift()); }));
  for (const t of tests.filter(t => t.timed)) await one(t);
  await browser.close();
  console.log(failed ? `${failed} of ${tests.length} page tests failed` : `all ${tests.length} page tests passed`);
  process.exit(failed ? 1 : 0);
})();
