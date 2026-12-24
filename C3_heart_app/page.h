// The web app. It must work without internet, so everything is in this file.
#pragma once

const char webpage[] = R"rawliteral(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover">
<meta name="mobile-web-app-capable" content="yes">
<meta name="apple-mobile-web-app-capable" content="yes">
<title>Stethoscope</title>
<style>
/* The trace is drawn on pink graph paper, as heart sounds always were.
   Colour means heartbeat: red for lub, blue for dub. Everything else is grey. */
:root {
  color-scheme: light dark;
  --page: #f3f4f9;  --sheet: #ffffff;  --ink: #1c2039;   --soft: #5a607e;  --line: #dfe2ec;  --well: #e6e8f1;
  --paper: #fff6f4; --grid: #fae3df;   --grid2: #f1c3bb;
  --lub: #c9184a;   --dub: #1f6fd6;    --noise: #b5a5ab; --good: #0b7a3e;  --warn: #8f5200;
  --tick: #0b7a3e;  --onlit: #ffffff;
}
@media (prefers-color-scheme: dark) {
  :root {
    --page: #12131c;  --sheet: #1d1f2c;  --ink: #f1f2fa;   --soft: #a5aac5;  --line: #2f3246;  --well: #2a2d3f;
    --paper: #241a20; --grid: #35262e;   --grid2: #553b47;
    --lub: #f0527f;   --dub: #5b9cf5;    --noise: #7f6e76; --good: #63d391;  --warn: #f2b75f;
    --tick: #1f9d57;  --onlit: #12131c;
  }
}
* { box-sizing: border-box; }
[hidden] { display: none !important; }
body { margin: 0; background: var(--page); color: var(--ink); font: 16px/1.45 ui-rounded, "SF Pro Rounded", "Google Sans", Roboto, "Segoe UI", system-ui, sans-serif; -webkit-tap-highlight-color: transparent; -webkit-text-size-adjust: 100%; }
h1, h2, h3, p, dl, dd, ul { margin: 0; padding: 0; }
button, select, input { font: inherit; color: inherit; }
:focus-visible { outline: 3px solid var(--dub); outline-offset: 2px; }
fieldset { border: 0; margin: 0; padding: 0; min-width: 0; }
fieldset:disabled { opacity: .5; }
canvas { display: block; width: 100%; }

.app { padding-bottom: calc(92px + env(safe-area-inset-bottom)); }
.monitor { display: contents; }
header { display: flex; justify-content: space-between; align-items: center; padding: 14px 20px 0; }
h1 { font-size: 16px; font-weight: 600; color: var(--soft); }
.link { display: flex; align-items: center; gap: 7px; font-size: 14px; color: var(--soft); }
.link i { width: 8px; height: 8px; border-radius: 50%; background: var(--noise); }
.link.on i { background: var(--good); }

/* Rate on the left, the two heart sounds on the right */
.hero { display: grid; grid-template-columns: 1fr auto; align-items: center; column-gap: 12px; padding: 10px 20px 0; }
h2 { grid-column: 1 / -1; font-size: 21px; font-weight: 650; line-height: 1.2; }
.rate strong { display: block; font-size: 92px; font-weight: 700; line-height: .98; letter-spacing: -.045em; margin-left: -4px; }
.rate span { font-size: 15px; color: var(--soft); }
.none .rate strong { color: var(--noise); }
.pair { display: flex; align-items: center; }
.disc { display: grid; place-items: center; border-radius: 50%; border: 3px solid; background: var(--paper); font-weight: 650; }
.disc.lub { width: 92px; height: 92px; border-color: var(--lub); font-size: 21px; }
.disc.dub { width: 66px; height: 66px; border-color: var(--dub); font-size: 17px; margin-left: -9px; }
.off { border-color: var(--line); color: var(--soft); background: transparent; }
.disc.lub.off, .disc.dub.off { border-color: var(--noise); border-style: dashed; }
.hit { animation: hit .42s ease-out; }
.lub.hit { --lit: var(--lub); }
.dub.hit { --lit: var(--dub); }
@keyframes hit { 0%, 30% { background: var(--lit); color: var(--onlit); transform: scale(1.09); } 100% { transform: none; } }
.tip { padding: 8px 20px 14px; color: var(--soft); min-height: 4.35em; }
.tip.warn { color: var(--warn); }

.stripbox { background: var(--paper); border-block: 1px solid var(--grid2); position: sticky; top: 0; z-index: 2; }
#strip { height: 184px; touch-action: pan-y; cursor: grab; }
.under { display: flex; gap: 10px; align-items: center; justify-content: space-between; padding: 12px 20px 0; }
.detail { padding: 10px 20px 0; min-height: 3.4em; }

button.plain { min-height: 44px; padding: 0 18px; border: 0; border-radius: 12px; background: var(--well); font-weight: 600; cursor: pointer; }
button.plain.main { background: var(--ink); color: var(--page); }

/* One choice out of a few */
.choice { display: grid; grid-auto-flow: column; grid-auto-columns: 1fr; padding: 3px; border-radius: 12px; background: var(--well); }
.choice label { position: relative; cursor: pointer; }
.choice input { position: absolute; inset: 0; opacity: 0; margin: 0; cursor: pointer; }
.choice span { display: grid; place-items: center; min-height: 38px; padding: 2px 13px; border-radius: 9px; font-size: 15px; text-align: center; line-height: 1.15; }
.choice small { font-size: 12px; color: var(--soft); }
.choice input:checked + span { background: var(--sheet); font-weight: 650; box-shadow: 0 1px 3px rgba(20, 24, 50, .2); }
.choice input:focus-visible + span { outline: 3px solid var(--dub); }

.side { padding: 0 20px; }
h3 { font-size: 19px; font-weight: 650; margin: 26px 0 10px; }
.sheet { background: var(--sheet); border-radius: 18px; }
.note { font-size: 14px; color: var(--soft); margin-top: 10px; }
.last { margin: 28px 0 8px; }

.checks { list-style: none; }
.checks li { display: flex; align-items: center; gap: 12px; padding: 13px 16px; }
.checks li + li, .row + .row { border-top: 1px solid var(--line); }
.checks i { flex: none; width: 24px; height: 24px; border-radius: 50%; border: 2px dashed var(--noise); }
.checks .yes i { border: 0; background: var(--tick) url("data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='none' stroke='white' stroke-width='3' stroke-linecap='round' stroke-linejoin='round'%3E%3Cpath d='M7 12.5l3.2 3.2L17 9'/%3E%3C/svg%3E"); }
.checks b { margin-left: auto; font-weight: 400; color: var(--soft); text-align: right; }
.checks .yes b { color: var(--ink); font-weight: 600; }

.pad { width: 100%; min-height: 128px; padding: 16px 20px; border: 2px solid var(--grid2); border-radius: 26px; background: var(--paper); text-align: center; cursor: pointer; touch-action: manipulation; user-select: none; -webkit-user-select: none; }
.pad:active { background: var(--grid); }
.pad strong { display: block; font-size: 25px; line-height: 1.25; }
.pad span { color: var(--soft); }

.three { display: grid; grid-template-columns: repeat(3, 1fr); padding: 14px 16px 4px; }
dt { font-size: 14px; color: var(--soft); }
dd { font-size: 23px; font-weight: 650; }
#trend { height: 150px; touch-action: pan-y; }
.trendbox .note { margin: 0; padding: 4px 16px 14px; min-height: 40px; }
details { padding: 0 16px 14px; }
summary { cursor: pointer; font-size: 15px; min-height: 28px; }
table { width: 100%; border-collapse: collapse; font-size: 15px; font-variant-numeric: tabular-nums; }
th, td { text-align: left; padding: 6px 0; border-top: 1px solid var(--line); font-weight: 400; }
th { color: var(--soft); }

.recbox { display: flex; align-items: center; gap: 18px; padding: 18px; }
.recbtn { flex: none; width: 92px; height: 92px; border-radius: 50%; border: 0; padding: 0; background: conic-gradient(var(--lub) var(--done, 0%), var(--well) 0); display: grid; place-items: center; cursor: pointer; }
.recbtn::before { content: ""; width: 78px; height: 78px; border-radius: 50%; background: var(--sheet); grid-area: 1 / 1; }
.recbtn i { grid-area: 1 / 1; width: 60px; height: 60px; border-radius: 50%; background: var(--lub); transition: .2s; }
.recbtn.busy i { width: 30px; height: 30px; border-radius: 8px; }
.recbtn:disabled { cursor: default; }
.recbox > div { flex: 1; min-width: 0; }
#recStatus { font-weight: 600; margin-bottom: 12px; min-height: 2.9em; }
#clip { height: 132px; cursor: pointer; }
.clipbox { background: var(--paper); border: 1px solid var(--grid2); border-radius: 14px; overflow: hidden; }
.transport { display: flex; align-items: center; gap: 12px; margin: 12px 0; }
.transport button { min-width: 92px; }
.transport span { font-variant-numeric: tabular-nums; font-size: 15px; color: var(--soft); white-space: nowrap; }
input[type=range] { flex: 1; width: 100%; min-width: 0; height: 32px; margin: 0; accent-color: var(--ink); }

.row { display: flex; align-items: center; justify-content: space-between; gap: 12px; padding: 13px 16px; min-height: 58px; }
.row.tall { display: block; }
.row.tall .choice { margin-top: 10px; }
.row small { display: block; font-size: 14px; color: var(--soft); }
.row a { color: var(--dub); font-weight: 600; padding: 11px 0; margin: -11px 0; }
select { min-height: 42px; padding: 0 12px; border-radius: 10px; border: 1px solid var(--line); background: var(--page); }
input[type=checkbox] { appearance: none; -webkit-appearance: none; flex: none; width: 52px; height: 32px; margin: 0; border-radius: 16px; background: var(--noise); position: relative; cursor: pointer; transition: background .15s; }
input[type=checkbox]::after { content: ""; position: absolute; left: 3px; top: 3px; width: 26px; height: 26px; border-radius: 50%; background: #fff; transition: transform .15s; }
input[type=checkbox]:checked { background: var(--tick); }
input[type=checkbox]:checked::after { transform: translateX(20px); }
.gap { margin-top: 12px; }

.meter { height: 14px; border-radius: 7px; background: var(--well); margin: 16px 16px 8px; overflow: hidden; }
.meter i { display: block; height: 100%; width: 0; border-radius: 7px; background: var(--good); transition: width .25s; }
.meter.bad i { background: var(--warn); }
.meterbox p { padding: 0 16px; }

nav { position: fixed; z-index: 3; left: 0; right: 0; bottom: 0; display: grid; grid-template-columns: repeat(3, 1fr); background: var(--sheet); border-top: 1px solid var(--line); padding: 6px 12px calc(6px + env(safe-area-inset-bottom)); }
nav button { display: grid; justify-items: center; gap: 2px; padding: 6px 0; border: 0; border-radius: 12px; background: none; color: var(--soft); font-size: 13px; font-weight: 600; cursor: pointer; }
nav svg { width: 26px; height: 26px; fill: none; stroke: currentColor; stroke-width: 2; stroke-linecap: round; }
nav [aria-selected=true] { color: var(--ink); background: var(--well); }

/* On a phone, Record and Sound get a short version of the top, so their
   controls are on screen straight away */
@media (max-width: 899px) {
  .short .pair, .short .tip:not(.warn), .short:not(.still) .under, .short:not(.still) .detail, .short.none .rate { display: none; }
  .short .hero { display: flex; flex-wrap: wrap; align-items: baseline; justify-content: space-between; padding-bottom: 12px; }
  .short .rate strong { display: inline; font-size: 34px; letter-spacing: -.02em; margin: 0 7px 0 0; }
  .short .tip { min-height: 0; padding-top: 0; }
  .short.flat .stripbox { position: static; }
}
@media (min-width: 900px) {
  .app { max-width: 1120px; margin: 0 auto; padding: 20px 24px 32px; display: grid; grid-template-columns: minmax(0, 1.4fr) minmax(340px, 1fr); column-gap: 36px; align-items: start; }
  header { grid-column: 1 / -1; padding: 0 0 12px; }
  .monitor { display: block; position: sticky; top: 20px; }
  .hero, .tip, .under, .detail { padding-left: 0; padding-right: 0; }
  .rate strong { font-size: 128px; }
  .disc.lub { width: 132px; height: 132px; font-size: 28px; }
  .disc.dub { width: 94px; height: 94px; font-size: 22px; }
  .stripbox { position: static; border: 1px solid var(--grid2); border-radius: 16px; overflow: hidden; }
  #strip { height: 270px; }
  .side { padding: 0; }
  nav { position: static; border: 0; border-radius: 16px; padding: 6px; }
}
@media (prefers-reduced-motion: reduce) {
  * { transition: none !important; }
  @keyframes hit { 0%, 60% { background: var(--lit); color: var(--onlit); } }
}
</style>
</head>
<body>
<div class="app none" id="app">

<header>
  <h1>Stethoscope</h1>
  <p class="link" id="link"><i></i><span id="linkText">Connecting</span></p>
</header>

<section class="monitor" aria-label="Live">
  <div class="hero">
    <h2 id="verdict" role="status">Connecting</h2>
    <p class="rate"><strong id="bpm">--</strong><span>beats per minute</span></p>
    <div class="pair" aria-hidden="true"><span class="disc lub off" id="lub">lub</span><span class="disc dub off" id="dub">dub</span></div>
  </div>
  <p class="tip" id="tip"></p>
  <div class="stripbox"><canvas id="strip" tabindex="0" role="img" aria-label="Live trace of the sound. Lub is red, dub is blue, other noise is grey. Use the left and right arrow keys to step through the beats, and space to pause."></canvas></div>
  <div class="under">
    <button class="plain" id="pause">Pause</button>
    <div class="choice" role="radiogroup" aria-label="Time shown">
      <label><input type="radio" name="span" value="3"><span>3 s</span></label>
      <label><input type="radio" name="span" value="6" checked><span>6 s</span></label>
      <label><input type="radio" name="span" value="12"><span>12 s</span></label>
    </div>
  </div>
  <p class="detail" id="detail"></p>
</section>

<div class="side">
<nav role="tablist" aria-label="Sections">
  <button role="tab" id="tab-beat" aria-controls="beat" aria-selected="true"><svg viewBox="0 0 26 26" aria-hidden="true"><circle cx="10" cy="13" r="7"/><circle cx="20.5" cy="13" r="3.5"/></svg>Beat</button>
  <button role="tab" id="tab-record" aria-controls="record" aria-selected="false"><svg viewBox="0 0 26 26" aria-hidden="true"><circle cx="13" cy="13" r="9.5"/><circle cx="13" cy="13" r="4.5" fill="currentColor"/></svg>Record</button>
  <button role="tab" id="tab-sound" aria-controls="sound" aria-selected="false"><svg viewBox="0 0 26 26" aria-hidden="true"><path d="M4 8h8M18 8h4M4 18h4M14 18h8"/><circle cx="15" cy="8" r="3"/><circle cx="11" cy="18" r="3"/></svg>Sound</button>
</nav>

<section id="beat" role="tabpanel" aria-labelledby="tab-beat">
  <h3>Is it a heartbeat?</h3>
  <ul class="checks sheet">
    <li id="loud"><i></i><span>Louder than the background</span><b id="loudVal"></b></li>
    <li id="steady"><i></i><span>Steady rhythm</span><b id="steadyVal"></b></li>
    <li id="two"><i></i><span>Lub, then dub</span><b id="twoVal"></b></li>
  </ul>
  <p class="note">Lub is the first heart sound, when the heart squeezes. Dub is the second, when it relaxes. Anything grey on the trace is other noise.</p>

  <h3>Check with your pulse</h3>
  <button class="pad" id="pad"><strong id="padBig">Tap on each beat</strong><span id="padSmall">Feel the pulse at your wrist or neck, and tap here in time with it.</span></button>

  <h3>This session</h3>
  <div class="sheet trendbox">
    <dl class="three">
      <div><dt>Lowest</dt><dd id="trendMin">--</dd></div>
      <div><dt>Average</dt><dd id="trendAvg">--</dd></div>
      <div><dt>Highest</dt><dd id="trendMax">--</dd></div>
    </dl>
    <canvas id="trend" role="img" aria-label="Heart rate during this session"></canvas>
    <p class="note" id="trendNote">Your heart rate is drawn here once a heartbeat is found.</p>
    <details id="trendMore"><summary>Show as a table</summary><table><thead><tr><th>Time</th><th>Beats per minute</th></tr></thead><tbody id="trendRows"></tbody></table></details>
  </div>
</section>

<section id="record" role="tabpanel" aria-labelledby="tab-record" hidden>
  <h3>Record</h3>
  <div class="recbox sheet">
    <button class="recbtn" id="recBtn" aria-label="Record"><i></i></button>
    <div>
      <p id="recStatus" role="status">Press the button, then stay still.</p>
      <div class="choice" role="radiogroup" aria-label="Length" id="lengths">
        <label><input type="radio" name="sec" value="5"><span>5 s</span></label>
        <label><input type="radio" name="sec" value="10" checked><span>10 s</span></label>
        <label id="longestBox" hidden><input type="radio" name="sec" value="20"><span id="longest"></span></label>
      </div>
    </div>
  </div>

  <div id="playback" hidden>
    <h3>Last recording</h3>
    <div class="clipbox"><canvas id="clip" role="img" aria-label="Trace of the recording, with lub in red and dub in blue"></canvas></div>
    <div class="transport">
      <button class="plain main" id="play">Play</button>
      <input type="range" id="seek" min="0" max="1000" value="0" aria-label="Position in the recording">
      <span id="clock">0:00</span>
    </div>
    <div class="sheet">
      <div class="row tall" id="versions"><span>Listen on</span>
        <div class="choice" role="radiogroup" aria-label="Listen on">
          <label><input type="radio" name="out" value="0" checked><span>Headphones</span></label>
          <label><input type="radio" name="out" value="1"><span>Phone speaker</span></label>
        </div>
      </div>
      <div class="row tall"><span>Speed</span>
        <div class="choice" role="radiogroup" aria-label="Speed">
          <label><input type="radio" name="speed" value="1" checked><span>Normal</span></label>
          <label><input type="radio" name="speed" value="0.5"><span>Half speed</span></label>
        </div>
      </div>
      <label class="row"><span>Volume</span>
        <select id="volume"><option value="0">Automatic</option><option value="1">1x</option><option value="2">2x</option><option value="4">4x</option><option value="8">8x</option><option value="16">16x</option></select>
      </label>
      <div class="row"><span>Save it</span><a id="download" href="#" download="heartbeat.wav">Download WAV</a></div>
    </div>
    <p class="note" id="playNote"></p>
    <audio id="player" preload="auto"></audio>
  </div>
</section>

<section id="sound" role="tabpanel" aria-labelledby="tab-sound" hidden>
  <fieldset id="controls">
    <h3>Listen to</h3>
    <div class="choice" role="radiogroup" aria-label="Listen to">
      <label><input type="radio" name="mode" value="0" checked><span>Heart</span></label>
      <label><input type="radio" name="mode" value="1"><span>Lungs</span></label>
      <label><input type="radio" name="mode" value="2"><span>Everything</span></label>
    </div>
    <div class="choice gap" role="radiogroup" aria-label="Heart sounds up to" id="tops">
      <label><input type="radio" name="top" value="100"><span>Low<small>to 100 Hz</small></span></label>
      <label><input type="radio" name="top" value="200" checked><span>Normal<small>to 200 Hz</small></span></label>
      <label><input type="radio" name="top" value="400"><span>Murmurs<small>to 400 Hz</small></span></label>
    </div>
    <p class="note" id="modeNote"></p>

    <h3>Clean up the sound</h3>
    <div class="sheet">
      <label class="row"><span>50 Hz hum filter<small>Removes the buzz of mains power</small></span><input type="checkbox" role="switch" id="hum" checked></label>
      <div class="row tall"><span>Noise reduction<small>Takes a few seconds to learn the background</small></span>
        <div class="choice" role="radiogroup" aria-label="Noise reduction">
          <label><input type="radio" name="quiet" value="0"><span>Off</span></label>
          <label><input type="radio" name="quiet" value="1"><span>Low</span></label>
          <label><input type="radio" name="quiet" value="2" checked><span>Medium</span></label>
          <label><input type="radio" name="quiet" value="3"><span>High</span></label>
        </div>
      </div>
      <label class="row"><span>Automatic gain<small>Keeps the trace a good height</small></span><input type="checkbox" role="switch" id="auto" checked></label>
      <label class="row"><span id="gainText">Gain 30 dB</span><input type="range" id="gain" min="0" max="60" value="30"></label>
    </div>
  </fieldset>

  <h3>Microphone level</h3>
  <div class="sheet meterbox">
    <div style="padding-top:1px"><div class="meter" id="meter" role="meter" aria-label="Microphone level" aria-valuemin="0" aria-valuemax="100"><i id="meterFill"></i></div></div>
    <p id="meterText"></p>
    <dl class="three" style="padding-bottom:14px">
      <div><dt>Level</dt><dd id="level">--</dd></div>
      <div><dt>RMS</dt><dd id="rms">--</dd></div>
      <div><dt>Peak</dt><dd id="peak">--</dd></div>
    </dl>
  </div>
  <p class="note" id="lost"></p>
</section>

<p class="note last">Rough guide only, not a medical device.</p>
</div>
</div>

<script>
const $ = id => document.getElementById(id);
const sleep = ms => new Promise(r => setTimeout(r, ms));
const clamp = (v, a, b) => Math.min(b, Math.max(a, v));
const LUB = 1, DUB = 2, BEAT = 3;             // BEAT: only one sound per beat, so it could be either

// ---------------- The trace ----------------
const KEEP = 6000;                            // points kept on the phone: one minute at 100 a second
const lows = new Int8Array(KEEP), highs = new Int8Array(KEEP);
let boot = -1, first = 0, next = 0;           // points first .. next - 1 are held
let sounds = [];                              // {start, at, end, kind}, oldest first
let live = null;                              // the board's last answer, null when not connected
let zero = null;                              // page time, in ms, of point 0

function take(d, time) {
  if (d.boot !== boot || d.first > next) {    // the board restarted, or this page was away too long
    boot = d.boot; first = next = d.first; sounds = []; zero = null; setFrozen(null);
  }
  d.lo.forEach((v, i) => { const p = (d.first + i) % KEEP; lows[p] = v; highs[p] = d.hi[i]; });
  next = Math.max(next, d.first + d.lo.length);
  first = Math.max(first, next - KEEP);

  // Each look covers the last 8 s again. The first 0.3 s of it is less certain.
  if (d.sounds.length) {
    const cut = d.from + 30, old = picked && picked.at;
    sounds = sounds.filter(s => s.at < cut && s.end > first)
      .concat(d.sounds.map(s => ({ start: d.from + s[0], at: d.from + s[1], end: d.from + s[2], kind: s[3] })).filter(s => s.at >= cut));
    if (picked) picked = sounds.find(s => Math.abs(s.at - old) < 5) || null;
  }
  const z = time - d.now * 10;                // the quickest answer gives the best estimate
  zero = zero === null ? z : Math.min(zero + 1, z);
}

// ---------------- Words ----------------
function describe(d) {
  if (!d) return ["Not connected", "Join the ESP32-Mic WiFi, then come back to this page.", true];
  if (!d.mic) return ["Microphone not detected", "Check the wires: OUT to GPIO 4, VDD to 3.3V, GND to GND.", true];
  const title = d.verdict === 2 ? "Heartbeat found" : d.verdict === 1 ? "Steady beat" : d.ready ? "No heartbeat yet" : "Listening";
  if (d.clip) return [title, "Too loud, so the sound is distorting. Press more lightly, or connect the mic's GAIN pin to GND.", true];
  if (d.verdict === 2) return [title, d.quality >= 60 ? "Good signal. Lub and dub are both clear." : "Fair signal. Hold still for a clearer one."];
  if (d.verdict === 1) return [title, "Only one sound per beat is clear, so it may not be a heart. Move the chestpiece a little."];
  if (!d.ready) return [title, "Hold still for 5 seconds."];
  if (d.faint) return [title, "Very quiet. Check the seal between the mic and the chestpiece.", true];
  return [title, "Press the chestpiece to bare skin, just left of the breastbone. Stay still and quiet."];
}

const secs = points => (points / 100).toFixed(2) + " s";

// What a tapped sound is, measured from its neighbours
function explain(list, s) {
  if (!s) return "That part is background noise, not a heart sound.";
  const i = list.indexOf(s), after = list.slice(i + 1), before = list.slice(0, i).reverse();
  if (s.kind === DUB) {
    const l = before.find(x => x.kind === LUB), n = after.find(x => x.kind === LUB), gap = l ? s.at - l.at : 99, rest = n ? n.at - s.at : 999;
    return (gap < 60 ? `This is a dub, ${secs(gap)} after its lub.` : "This is a dub.") + (rest < 200 ? ` The next lub comes after ${rest > gap ? "a longer rest of " : ""}${secs(rest)}.` : "");
  }
  const b = after.find(x => x.kind !== DUB), d = after.find(x => x.kind === DUB);
  let t = s.kind === LUB ? "This is a lub." : "This is a beat, but only one of its sounds is clear.";
  if (d && d.at - s.at < 60 && (!b || d.at < b.at)) t += ` Its dub follows ${secs(d.at - s.at)} later.`;
  if (b && b.at - s.at < 200) t += ` The next beat comes after ${secs(b.at - s.at)}, which is ${Math.round(6000 / (b.at - s.at))} BPM.`;
  return t;
}

// ---------------- Tapping along ----------------
function tapRate(times) {                     // in ms. 0 until there are 5 taps
  if (times.length < 5) return 0;
  const g = times.slice(1).map((t, i) => t - times[i]).sort((a, b) => a - b);
  return Math.round(60000 / g[g.length >> 1]);
}
function compare(you, sound) {
  if (!sound) return "There is no heartbeat in the sound to compare it with yet.";
  if (Math.abs(sound - you) <= Math.max(5, you * 0.08)) return `The sound says ${sound}. They match, so this is your heartbeat.`;
  const r = sound / you;
  if (r > 1.8 && r < 2.2) return `The sound says ${sound}, twice as fast. It may be counting the lub and the dub as two beats.`;
  if (r > 0.45 && r < 0.55) return `The sound says ${sound}, half as fast. Did you tap once for each beat?`;
  return `The sound says ${sound}. They don't match, so it may be hearing something else.`;
}

// ---------------- Audio of a recording ----------------
function softLimit(x) {                       // straight up to 0.8, then bends, never passes 1
  const a = Math.abs(x);
  if (a <= 0.8) return x;
  const e = (a - 0.8) * 5;
  return Math.sign(x) * (0.8 + 0.2 * e / (1 + e));
}
function autoVolume(x, rate) {                // makes the typical beat loud, whatever the loudest knock
  const peaks = [];
  for (let i = 0; i < x.length; i += rate) {
    let m = 0;
    for (let k = i; k < Math.min(i + rate, x.length); k++) m = Math.max(m, Math.abs(x[k]));
    if (i + rate / 2 <= x.length || !i) peaks.push(m);
  }
  peaks.sort((a, b) => a - b);
  return clamp(0.7 / Math.max(peaks[peaks.length >> 1], 1e-6), 1, 3000);
}
function upsample4(x) {                       // to 16 kHz: some phones refuse to play lower rates
  const R = 8, taps = [], y = new Float32Array(x.length * 4);
  for (let p = 0; p < 4; p++) taps.push(Array.from({ length: 2 * R }, (_, k) => {
    const t = k - R + 1 - p / 4;
    return t === 0 ? 1 : Math.cos(Math.PI * t / (2 * R)) ** 2 * Math.sin(Math.PI * t) / (Math.PI * t);
  }));
  for (let i = 0; i < x.length; i++) for (let p = 0; p < 4; p++) {
    let s = 0;
    for (let k = 0; k < 2 * R; k++) s += (x[i + k - R + 1] || 0) * taps[p][k];
    y[4 * i + p] = s;
  }
  return y;
}
function makeAudio(x, gain, speaker) {        // 4 kHz volts in, 16 kHz sound out
  const y = upsample4(x.map(v => softLimit(v * gain)));
  // Phone speakers can't play sounds this low, so move them up around 400 Hz
  if (speaker) for (let i = 0; i < y.length; i++) y[i] = softLimit(1.5 * y[i] * Math.sin(2 * Math.PI * 400 * i / 16000));
  return y;
}
function makeWav(y, rate) {
  const b = new ArrayBuffer(44 + 2 * y.length), v = new DataView(b);
  const word = (o, s) => [...s].forEach((c, i) => v.setUint8(o + i, c.charCodeAt(0)));
  word(0, "RIFF"); v.setUint32(4, 36 + 2 * y.length, true); word(8, "WAVEfmt "); v.setUint32(16, 16, true);
  v.setUint16(20, 1, true); v.setUint16(22, 1, true); v.setUint32(24, rate, true); v.setUint32(28, rate * 2, true);
  v.setUint16(32, 2, true); v.setUint16(34, 16, true); word(36, "data"); v.setUint32(40, 2 * y.length, true);
  for (let i = 0; i < y.length; i++) v.setInt16(44 + 2 * i, Math.round(clamp(y[i], -1, 1) * 32767), true);
  return b;
}

// ---------------- Drawing ----------------
let color = {}, font = "";
function readColors() {
  const s = getComputedStyle(document.documentElement);
  for (const n of ["ink", "soft", "line", "paper", "grid", "grid2", "lub", "dub", "noise"]) color[n] = s.getPropertyValue("--" + n).trim();
  font = "600 13px " + getComputedStyle(document.body).fontFamily;
}
function sharp(cv) {                          // canvas sized for this screen, or null while hidden
  const w = cv.clientWidth, h = cv.clientHeight, r = Math.min(window.devicePixelRatio || 1, 2);
  if (!w || !h) return null;
  if (cv.width !== Math.round(w * r) || cv.height !== Math.round(h * r)) { cv.width = Math.round(w * r); cv.height = Math.round(h * r); }
  const c = cv.getContext("2d");
  c.setTransform(r, 0, 0, r, 0, 0);
  c.clearRect(0, 0, w, h);
  c.font = font;
  return [c, w, h];
}

// v: from, span (in points), first, next, lo(p), hi(p), sounds, picked, head
function paint(cv, v) {
  const s = sharp(cv);
  if (!s) return;
  const [c, W, H] = s, k = W / v.span, mid = (H + 12) / 2, tall = (H - 48) / 200, X = p => (p - v.from) * k;

  // Graph paper: a small square is 0.2 s, a large one 1 s
  const rule = (step, style) => {
    c.strokeStyle = style; c.lineWidth = 1; c.beginPath();
    for (let p = Math.ceil(v.from / step) * step; p < v.from + v.span; p += step) { c.moveTo(X(p), 0); c.lineTo(X(p), H); }
    for (let y = mid % (step * k); y < H; y += step * k) { c.moveTo(0, y); c.lineTo(W, y); }
    c.stroke();
  };
  if (20 * k > 8) rule(20, color.grid);
  rule(100, color.grid2);

  if (v.picked) {                             // the whole beat, from this sound to the same one in the next beat
    const n = v.sounds.find(x => x.at > v.picked.at && x.kind === v.picked.kind);
    c.globalAlpha = 0.09; c.fillStyle = color.ink;
    c.fillRect(X(v.picked.at), 0, ((n ? n.at : v.picked.at + 2) - v.picked.at) * k, H);
    c.globalAlpha = 1;
  }

  const a = Math.max(v.first, Math.floor(v.from) - 1), b = Math.min(v.next - 1, Math.ceil(v.from + v.span) + 1);
  const outline = (p, q) => {
    p = Math.max(p, a); q = Math.min(q, b);
    if (q <= p) return;
    c.moveTo(X(p), mid - Math.max(v.hi(p) * tall, 0.8));
    for (let i = p + 1; i <= q; i++) c.lineTo(X(i), mid - Math.max(v.hi(i) * tall, 0.8));
    for (let i = q; i >= p; i--) c.lineTo(X(i), mid - Math.min(v.lo(i) * tall, -0.8));
    c.closePath();
  };
  const seen = v.sounds.filter(x => x.end > a && x.start < b);
  let p = a;
  c.beginPath();
  for (const x of seen) { outline(p, x.start); p = x.end; }
  outline(p, b);
  c.fillStyle = color.noise; c.fill();
  for (const dub of [false, true]) {
    c.beginPath();
    for (const x of seen) if ((x.kind === DUB) === dub) outline(x.start, x.end);
    c.fillStyle = dub ? color.dub : color.lub; c.fill();
  }

  c.textAlign = "center";
  const named = 26 * k > 26;                  // room to name every sound?
  for (const x of seen) {
    c.fillStyle = color.paper; c.beginPath(); c.arc(X(x.at), 10, 6, 0, 7); c.fill();
    c.fillStyle = x.kind === DUB ? color.dub : color.lub; c.beginPath(); c.arc(X(x.at), 10, 4, 0, 7); c.fill();
    if (named || x === v.picked) { c.fillStyle = color.ink; c.fillText(["", "lub", "dub", "beat"][x.kind], X(x.at), 28); }
  }

  c.fillStyle = color.soft; c.fillRect(12, H - 11, 100 * k, 2);
  c.textAlign = "left"; c.fillText("1 second", 18 + 100 * k, H - 6);
  if (v.head !== undefined) { c.fillStyle = color.ink; c.fillRect(X(v.head) - 1, 0, 2, H); }
}

// ---------------- Live view ----------------
let span = 600, frozen = null, picked = null; // frozen: right edge of the view while paused, in points
const strip = $("strip");

function liveEdge(t) { return zero === null ? next : Math.min((t - zero) / 10 - 45, next); }      // 0.45 s behind, so it moves smoothly
function rightEdge(t) { return frozen === null ? liveEdge(t) : clamp(frozen, Math.min(first + span, next), next); }

function setFrozen(edge) {
  frozen = edge;
  if (edge === null) picked = null;
  $("pause").textContent = edge === null ? "Pause" : "Back to live";
  $("pause").classList.toggle("main", edge !== null);
  $("app").classList.toggle("still", edge !== null);
  showDetail();
}
function showDetail(text) {
  $("detail").textContent = text || (picked ? explain(sounds, picked) : frozen === null ? "Tap a beat to measure it. Drag to look back." : "Paused. Tap a beat to measure it, or drag to look back up to a minute.");
}
function pick(point) {
  const near = sounds.filter(s => point >= s.start - 6 && point <= s.end + 6).sort((a, b) => Math.abs(a.at - point) - Math.abs(b.at - point))[0];
  if (frozen === null) setFrozen(rightEdge(performance.now()));
  picked = near || null;
  showDetail(near ? "" : point < first || point >= next ? "" : explain(sounds, null));
}

let drag = null;
strip.addEventListener("pointerdown", e => {
  drag = { x: e.clientX, edge: rightEdge(performance.now()), moved: false };
  if (strip.setPointerCapture) strip.setPointerCapture(e.pointerId);
});
strip.addEventListener("pointermove", e => {
  if (!drag) return;
  const dx = e.clientX - drag.x;
  if (!drag.moved && Math.abs(dx) < 7) return;
  if (!drag.moved) { drag.moved = true; setFrozen(drag.edge); }
  frozen = clamp(drag.edge - dx * span / strip.clientWidth, Math.min(first + span, next), next);
});
strip.addEventListener("pointerup", e => {
  if (drag && !drag.moved) pick(drag.edge - span + (e.clientX - strip.getBoundingClientRect().left) * span / strip.clientWidth);
  drag = null;
});
strip.addEventListener("pointercancel", () => { drag = null; });
strip.addEventListener("keydown", e => {
  const step = { ArrowLeft: -1, ArrowRight: 1 }[e.key];
  if (e.key === " " || e.key === "Enter") setFrozen(frozen === null ? rightEdge(performance.now()) : null);
  else if (step && sounds.length) {
    if (frozen === null) setFrozen(rightEdge(performance.now()));
    const i = picked ? sounds.indexOf(picked) + step : sounds.length - 1;
    picked = sounds[clamp(i, 0, sounds.length - 1)];
    if (picked.at < frozen - span + 20 || picked.at > frozen - 20) frozen = clamp(picked.at + span / 2, Math.min(first + span, next), next);
    showDetail();
  } else return;
  e.preventDefault();
});
$("pause").addEventListener("click", () => setFrozen(frozen === null ? rightEdge(performance.now()) : null));

// The discs light up in time with the heart. Each beat is found a moment after
// it is heard, so they follow the rhythm on from the last one.
const lit = { lub: 0, dub: 0 };               // the beat each disc last lit up for, in points
function flash(id, at, now) {
  if (Math.abs(at - lit[id]) < live.period / 2) return;                // the same beat, placed a little better
  lit[id] = at;
  if (now - at > 15) return;                  // too late, it would look out of time
  $(id).classList.remove("hit");
  void $(id).offsetWidth;                     // restarts the animation
  $(id).classList.add("hit");
}
function beatDiscs(t) {
  if (!live || !live.verdict || !live.period || zero === null) return;
  let i = sounds.length - 1;
  while (i >= 0 && sounds[i].kind === DUB) i--;
  if (i < 0) return;
  const now = (t - zero) / 10, at = sounds[i].at, dub = Math.floor((now - at - live.gap) / live.period);
  if (now - at > 400) return;
  flash("lub", at + Math.floor((now - at) / live.period) * live.period, now);
  if (live.verdict === 2 && dub >= 0) flash("dub", at + live.gap + dub * live.period, now);
}

function frame(t) {
  requestAnimationFrame(frame);
  const edge = rightEdge(t);
  paint(strip, { from: edge - span, span, first, next, lo: p => lows[p % KEEP], hi: p => highs[p % KEEP], sounds, picked });
  beatDiscs(t);
  if (clip && !player.paused) showClip();
}

// ---------------- Beat ----------------
function check(id, yes, text) { $(id).classList.toggle("yes", yes); $(id + "Val").textContent = text; }
function showState() {
  const d = live, [title, tip, warn] = describe(d), found = !!d && d.mic && d.verdict > 0;
  if ($("verdict").textContent !== title) $("verdict").textContent = title;
  $("tip").textContent = tip;
  $("tip").classList.toggle("warn", !!warn);
  $("bpm").textContent = found ? d.bpm : "--";
  $("app").classList.toggle("none", !found);
  $("lub").classList.toggle("off", !found);
  $("dub").classList.toggle("off", !found || d.verdict < 2);
  $("lub").textContent = found && d.verdict === 1 ? "beat" : "lub";
  $("link").classList.toggle("on", !!d);
  $("linkText").textContent = d ? "Connected" : "Not connected";

  const hears = d && d.mic && d.ready;
  check("loud", !!hears && d.contrast >= 2, !hears ? "" : (d.contrast >= 20 ? "over 20" : d.contrast.toFixed(d.contrast < 10 ? 1 : 0)) + " times");
  check("steady", found, found ? "every " + secs(d.period) : hears ? "not yet" : "");
  check("two", found && d.verdict === 2, found && d.verdict === 2 ? secs(d.gap) + " apart" : found ? "one sound only" : hears ? "not yet" : "");
}

let taps = [];
function tap(t) {
  if (taps.length && t - taps[taps.length - 1] > 3000) taps = [];
  if (taps.length && t - taps[taps.length - 1] < 200) return;          // the same tap, twice
  taps = taps.concat(t).slice(-12);
  const you = tapRate(taps);
  $("padBig").textContent = you ? `Your pulse is ${you} BPM` : "Keep going";
  $("padSmall").textContent = you ? compare(you, live && live.verdict ? live.bpm : 0) : `${5 - taps.length} more ${taps.length === 4 ? "tap" : "taps"}`;
}
$("pad").addEventListener("pointerdown", e => tap(e.timeStamp || performance.now()));
$("pad").addEventListener("keydown", e => { if ((e.key === " " || e.key === "Enter") && !e.repeat) { e.preventDefault(); tap(e.timeStamp || performance.now()); } });

let trend = [], point = -1;                   // {t (ms), bpm}, one every 2 s
function addTrend(t) {
  if (!live || !live.verdict || (trend.length && t - trend[trend.length - 1].t < 2000)) return;
  trend = trend.concat({ t, bpm: live.bpm }).slice(-900);              // half an hour
  const b = trend.map(x => x.bpm);
  $("trendMin").textContent = Math.min(...b);
  $("trendAvg").textContent = Math.round(b.reduce((x, y) => x + y) / b.length);
  $("trendMax").textContent = Math.max(...b);
  if (point < 0) $("trendNote").textContent = "Touch the line to read a value.";
  drawTrend();
  if ($("trendMore").open) fillTable(t);
}
const ago = ms => ms < 5000 ? "now" : ms < 90000 ? Math.round(ms / 1000) + " s ago" : Math.round(ms / 60000) + " min ago";
function fillTable(t) {
  const step = Math.max(1, Math.ceil(trend.length / 12)), rows = [];
  for (let i = trend.length - 1; i >= 0; i -= step) {
    const tr = document.createElement("tr");
    for (const x of [ago(t - trend[i].t), trend[i].bpm]) { const td = document.createElement("td"); td.textContent = x; tr.appendChild(td); }
    rows.push(tr);
  }
  $("trendRows").replaceChildren(...rows);
}
function drawTrend() {
  const s = sharp($("trend"));
  if (!s || !trend.length) return;
  const [c, W, H] = s, L = 44, R = 18, T = 12, B = 12, b = trend.map(x => x.bpm);
  let lo = Math.floor((Math.min(...b) - 5) / 10) * 10, hi = Math.ceil((Math.max(...b) + 5) / 10) * 10;
  const t0 = trend[0].t, t1 = Math.max(trend[trend.length - 1].t, t0 + 30000);
  const X = t => L + (t - t0) / (t1 - t0) * (W - L - R), Y = v => T + (hi - v) / (hi - lo) * (H - T - B);
  c.textAlign = "right"; c.lineWidth = 1;
  for (const v of [lo, (lo + hi) / 2, hi]) { c.fillStyle = color.line; c.fillRect(L, Math.round(Y(v)), W - L - R, 1); c.fillStyle = color.soft; c.fillText(v, L - 8, Y(v) + 4); }
  c.strokeStyle = color.ink; c.lineWidth = 2; c.lineJoin = c.lineCap = "round"; c.beginPath();
  trend.forEach((x, i) => { if (i && x.t - trend[i - 1].t < 8000) c.lineTo(X(x.t), Y(x.bpm)); else { c.moveTo(X(x.t) - 0.1, Y(x.bpm)); c.lineTo(X(x.t), Y(x.bpm)); } });
  c.stroke();
  const e = trend[point >= 0 ? Math.min(point, trend.length - 1) : trend.length - 1];
  if (point >= 0) { c.fillStyle = color.soft; c.fillRect(X(e.t), T, 1, H - T - B); }
  c.fillStyle = color.ink; c.beginPath(); c.arc(X(e.t), Y(e.bpm), 5, 0, 7); c.fill();
}
function readTrend(e) {
  if (!trend.length) return;
  const box = $("trend").getBoundingClientRect(), t0 = trend[0].t, t1 = Math.max(trend[trend.length - 1].t, t0 + 30000);
  const t = t0 + (e.clientX - box.left - 44) / (box.width - 62) * (t1 - t0);
  point = trend.reduce((m, x, i) => Math.abs(x.t - t) < Math.abs(trend[m].t - t) ? i : m, 0);
  $("trendNote").textContent = `${trend[point].bpm} BPM, ${ago(performance.now() - trend[point].t)}`;
  drawTrend();
}
$("trend").addEventListener("pointerdown", readTrend);
$("trend").addEventListener("pointermove", readTrend);
$("trend").addEventListener("pointerleave", () => { point = -1; if (trend.length) $("trendNote").textContent = "Touch the line to read a value."; drawTrend(); });
$("trendMore").addEventListener("toggle", () => fillTable(performance.now()));

// ---------------- Record ----------------
const player = $("player");
let clip = null, clipId = 0, busyLoading = false, blobUrl = null;      // clip: {x (volts), lo, hi, sounds, seconds, heart}
const chosen = name => { const e = [...document.querySelectorAll(`input[name=${name}]`)].find(x => x.checked); return e ? +e.value : 0; };
const minutes = s => Math.floor(s / 60) + ":" + String(Math.floor(s % 60)).padStart(2, "0");

$("recBtn").addEventListener("click", async () => {
  player.pause();
  $("recBtn").disabled = true;
  try {
    const r = await getJson("/record?sec=" + chosen("sec"));
    if (!r.ok) throw new Error(r.error);
    $("recStatus").textContent = "Recording. Stay still.";
  } catch (e) {
    $("recStatus").textContent = "Could not record: " + e.message + ".";
    $("recBtn").disabled = false;
  }
});

function showRecording(d) {
  const r = d.rec, on = r.state === 1;
  $("recBtn").disabled = on || busyLoading;
  $("recBtn").classList.toggle("busy", on);
  $("recBtn").style.setProperty("--done", on ? 100 * r.progress + "%" : "0%");
  $("controls").disabled = on;
  $("longestBox").hidden = d.longest <= 10;
  if (d.longest <= 10 && chosen("sec") === 20) document.querySelector('[name=sec][value="10"]').checked = true;
  $("longest").textContent = d.longest + " s";
  if (on) {
    player.pause();
    const left = Math.ceil(r.seconds * (1 - r.progress));
    $("recStatus").textContent = left > 0 ? `Recording. Stay still for ${left} s.` : "Finding the beats";
  }
  if (r.state === 2 && r.id !== clipId && !busyLoading) loadClip(r.id);
}

async function loadClip(id) {
  busyLoading = true;
  $("recStatus").textContent = "Loading the recording";
  try {
    const info = await getJson("/recording.json", 8000);
    if (!info.ok) throw new Error(info.error);
    const stop = new AbortController(), timer = setTimeout(() => stop.abort(), 30000);
    let pcm;
    try { pcm = new Int16Array(await (await fetch("/recording.wav?id=" + id, { signal: stop.signal })).arrayBuffer(), 44); }
    finally { clearTimeout(timer); }
    const x = Float32Array.from(pcm, v => v / 32767 * info.volts);
    clip = { x, rate: info.rate, seconds: x.length / info.rate, heart: info.mode === 0, sounds: info.sounds.map(s => ({ start: s[0] / 10, at: s[1] / 10, end: s[2] / 10, kind: s[3] })) };
    const n = Math.floor(x.length / 40);
    clip.lo = new Float32Array(n); clip.hi = new Float32Array(n);
    for (let i = 0; i < n; i++) { const part = x.subarray(40 * i, 40 * i + 40); clip.lo[i] = Math.min(...part); clip.hi[i] = Math.max(...part); }
    clipId = id;
    $("playback").hidden = false;
    $("versions").hidden = !clip.heart;
    mixClip();
    $("recStatus").textContent = `Recorded ${clip.seconds.toFixed(0)} s.`;
  } catch (e) {
    $("recStatus").textContent = "Could not load the recording: " + e.message + ".";
    await sleep(2000);                        // then the next answer from the board tries again
  }
  busyLoading = false;
  lastHeard = performance.now();
}

// Makes the sound for the chosen volume and output. Nothing is downloaded again.
function mixClip() {
  if (!clip) return;
  const speaker = clip.heart && chosen("out") === 1, playing = !player.paused, at = player.currentTime || 0;
  clip.gain = +$("volume").value || autoVolume(clip.x, clip.rate);
  if (blobUrl) URL.revokeObjectURL(blobUrl);
  blobUrl = URL.createObjectURL(new Blob([makeWav(makeAudio(clip.x, clip.gain, speaker), 16000)], { type: "audio/wav" }));
  player.src = blobUrl;
  $("download").href = blobUrl;
  if (at) player.currentTime = at;
  player.defaultPlaybackRate = player.playbackRate = chosen("speed") || 1;
  $("playNote").textContent = speaker ? "The pitch is raised so a phone speaker can play it. Use headphones for the real sound." : "Use headphones. Phone and laptop speakers can't play sounds this low.";
  if (playing) player.play().catch(() => {});
  showClip();
}
function showClip() {
  if (!clip) return;
  const t = player.currentTime || 0, g = 100 * clip.gain;
  paint($("clip"), { from: 0, span: clip.lo.length, first: 0, next: clip.lo.length, lo: p => 100 * softLimit(clip.lo[p] * g / 100), hi: p => 100 * softLimit(clip.hi[p] * g / 100), sounds: clip.sounds, head: t * 100 });
  $("seek").value = Math.round(1000 * t / clip.seconds);
  $("clock").textContent = minutes(t) + " / " + minutes(Math.round(clip.seconds));
}
const seekTo = part => { player.currentTime = clamp(part, 0, 0.999) * clip.seconds; showClip(); };
$("play").addEventListener("click", () => player.paused ? player.play().catch(() => {}) : player.pause());
player.addEventListener("play", () => { $("play").textContent = "Pause"; });
player.addEventListener("pause", () => { $("play").textContent = "Play"; showClip(); });
player.addEventListener("ended", () => { player.currentTime = 0; $("play").textContent = "Play"; showClip(); });
$("seek").addEventListener("input", () => seekTo($("seek").value / 1000));
$("clip").addEventListener("pointerdown", e => { const b = $("clip").getBoundingClientRect(); seekTo((e.clientX - b.left) / b.width); });
$("volume").addEventListener("change", mixClip);

// ---------------- Sound settings ----------------
// Every answer from the board brings its settings, so several phones stay in
// step. Answers asked for before the last change here are ignored.
let holdUntil = 0;
async function send(change) {
  holdUntil = Infinity;
  try { await getJson("/set?" + change); } catch (e) { }
  holdUntil = performance.now();
}
function showSettings(d) {
  for (const name of ["mode", "top", "quiet"]) document.querySelectorAll(`input[name=${name}]`).forEach(e => { e.checked = +e.value === d[name]; });
  $("hum").checked = !!d.hum;
  $("auto").checked = !!d.auto;
  $("gain").value = d.gain;
  showGain();
  showMode(d.mode);
}
function showGain() { $("gainText").textContent = "Gain " + $("gain").value + " dB"; }
function showMode(m) {
  $("tops").hidden = m !== 0;
  $("modeNote").textContent = ["For heart sounds, normal is best to start with.", "100 to 1000 Hz, for breathing. The heart rate still works.", "20 to 1500 Hz: heart, lungs and the room together."][m];
}
$("hum").addEventListener("change", () => send("hum=" + ($("hum").checked ? 1 : 0)));
$("auto").addEventListener("change", () => send($("auto").checked ? "auto=1" : "auto=0&gain=" + $("gain").value));
$("gain").addEventListener("input", () => { $("auto").checked = false; holdUntil = performance.now() + 2000; showGain(); });
$("gain").addEventListener("change", () => send("auto=0&gain=" + $("gain").value));

document.addEventListener("change", e => {
  const n = e.target.name, v = +e.target.value;
  if (n === "span") { const old = span; span = v * 100; if (frozen !== null && picked) frozen = clamp(picked.at + span / 2, Math.min(first + span, next), next); else if (frozen !== null) frozen = clamp(frozen - old / 2 + span / 2, Math.min(first + span, next), next); }
  else if (n === "out" || n === "speed") mixClip();
  else if (n === "mode" || n === "top" || n === "quiet") { if (n === "mode") showMode(v); send(n + "=" + v); }
});

function showLevel(d) {
  const part = d.mic ? clamp((d.level + 70) / 60, 0, 1) : 0, bad = d.mic && (d.clip || d.faint);
  $("meterFill").style.width = 100 * part + "%";
  $("meter").classList.toggle("bad", !!bad);
  $("meter").setAttribute("aria-valuenow", Math.round(100 * part));
  $("meterText").textContent = !d.mic ? "Microphone not detected." : d.clip ? "Too loud, the sound is distorting." : d.faint ? "Very quiet. Check the seal between the mic and the chestpiece." : "The microphone is working.";
  $("level").textContent = d.mic ? d.level.toFixed(0) + " dB" : "--";
  $("rms").textContent = d.rms.toFixed(3);
  $("peak").textContent = d.peak.toFixed(3);
  $("lost").textContent = d.lost ? `Sound was lost ${d.lost} ${d.lost === 1 ? "time" : "times"} because the board was too busy.` : "";
}

// ---------------- Sections ----------------
const TABS = ["beat", "record", "sound"];
function openTab(name) {
  for (const t of TABS) { $(t).hidden = t !== name; $("tab-" + t).setAttribute("aria-selected", t === name); $("tab-" + t).tabIndex = t === name ? 0 : -1; }
  $("app").classList.toggle("short", name !== "beat");
  $("app").classList.toggle("flat", name === "record");
  scrollTo(0, 0);
  drawTrend(); showClip();
}
TABS.forEach((t, i) => {
  $("tab-" + t).addEventListener("click", () => openTab(t));
  $("tab-" + t).addEventListener("keydown", e => { const s = { ArrowLeft: 2, ArrowRight: 1 }[e.key]; if (s) { const n = TABS[(i + s) % 3]; openTab(n); $("tab-" + n).focus(); } });
});

// ---------------- Talking to the board ----------------
async function getJson(url, ms = 4000) {
  const stop = new AbortController(), timer = setTimeout(() => stop.abort(), ms);
  try { return await (await fetch(url, { signal: stop.signal })).json(); }
  finally { clearTimeout(timer); }
}
let lastHeard = 0;
async function update() {
  const asked = performance.now();
  try {
    const d = await getJson("/live?since=" + (boot < 0 ? -1 : next)), t = performance.now();
    lastHeard = t;
    live = d;
    take(d, t);
    if (asked > holdUntil) showSettings(d);
    showLevel(d);
    showRecording(d);
    addTrend(t);
  } catch (e) {
    if (performance.now() - lastHeard > 3000 && !busyLoading) live = null;
  }
  showState();
  if (picked) showDetail();
}
(async () => {
  readColors();
  matchMedia("(prefers-color-scheme: dark)").addEventListener("change", () => { readColors(); drawTrend(); showClip(); });
  window.addEventListener("resize", () => { drawTrend(); showClip(); });
  openTab("beat"); showDetail(); showMode(0); showGain();
  requestAnimationFrame(frame);
  // An uneven pace: WiFi bursts at a steady one could look like a pulse to the mic
  for (;;) { await update(); await sleep(next < (live ? live.now : 0) - 60 ? 20 : 170 + 160 * Math.random()); }
})();
</script>
</body>
</html>
)rawliteral";
