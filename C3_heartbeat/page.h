// The web page served by the stethoscope
#pragma once
#include <Arduino.h>

const char webpage[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>ESP32 Stethoscope</title>

<style>
body { font-family: Arial, sans-serif; background: #111827; color: white; text-align: center; margin: 0; padding: 15px; }
h2 { color: #38bdf8; }
.card { background: #1f2937; padding: 15px; margin: 12px auto; border-radius: 12px; max-width: 600px; }
canvas { width: 100%; height: 220px; background: #000; border-radius: 8px; }
.value { font-size: 25px; color: #4ade80; }
.big { font-size: 38px; font-weight: bold; color: #4ade80; }
.big.none { font-size: 24px; color: #9ca3af; }
.label { color: #9ca3af; }
.row { display: flex; gap: 10px; justify-content: center; flex-wrap: wrap; max-width: 630px; margin: auto; }
.row .card { flex: 1; min-width: 140px; margin: 6px; }
button { font-size: 18px; padding: 12px 28px; border: none; border-radius: 8px; background: #dc2626; color: white; cursor: pointer; }
button:disabled { opacity: .5; cursor: default; }
.mode button { background: #374151; font-size: 15px; padding: 10px 16px; margin: 4px; }
.mode button.active { background: #0369a1; }
input[type=range] { width: 90%; }
input[type=checkbox] { width: 20px; height: 20px; vertical-align: middle; }
audio { width: 100%; margin-top: 12px; }
a { color: #38bdf8; }
[hidden] { display: none !important; }
</style>
</head>

<body>

<h2>ESP32-C3 Stethoscope</h2>

<div class="card" id="heartCard">
  <div class="big none" id="bpm">Listening...</div>
  <p class="label">Signal: <span id="quality">-</span></p>
</div>

<div class="card">
  <canvas id="graph"></canvas>
  <p class="label" id="waveLabel">Live Waveform</p>
</div>

<div class="card">
  <p class="label">Filter</p>
  <div class="mode">
    <button id="m0" class="ctl" onclick="setMode(0)">&#10084; Heart<br><small>25-150 Hz</small></button>
    <button id="m1" class="ctl" onclick="setMode(1)">Lung<br><small>100-1000 Hz</small></button>
    <button id="m2" class="ctl" onclick="setMode(2)">Wide<br><small>20-1500 Hz</small></button>
  </div>
  <p><label><input type="checkbox" id="auto" class="ctl" checked onchange="sendGain()"> Auto gain</label></p>
  <p class="label"><label for="gain">Gain: <span id="gainVal">30</span> dB</label></p>
  <input type="range" id="gain" class="ctl" min="0" max="60" step="1" value="30" oninput="slide()" onchange="sendGain()">
</div>

<div class="card">
  <button id="recBtn" onclick="startRecording()">&#9679; Record</button>
  <p class="label" id="recStatus">Press Record, then keep still</p>
  <div id="playback" hidden>
    <div class="mode" id="versions">
      <button id="v0" onclick="play(0)">Original<br><small>headphones</small></button>
      <button id="v1" onclick="play(1)">Phone speaker<br><small>higher pitch</small></button>
    </div>
    <audio id="player" controls></audio>
    <p><a id="download" href="/recording.wav" download="heartbeat.wav">Download original WAV</a></p>
  </div>
</div>

<div class="row">
  <div class="card"><p class="label">RMS</p><div class="value" id="rms">0</div></div>
  <div class="card"><p class="label">Peak</p><div class="value" id="peak">0</div></div>
  <div class="card"><p class="label">Level</p><div class="value" id="db">-</div></div>
</div>

<p class="label">Rough guide only, not a medical device.</p>

<script>
const $ = id => document.getElementById(id);
const sleep = ms => new Promise(r => setTimeout(r, ms));
const canvas = $("graph"), ctx = canvas.getContext("2d");

let mode = 0, busy = false, recording = false, blobUrl = null, recId = 0;
let lastData = Date.now();   // when the board last answered
let loadingWav = false;      // the board answers nothing else while sending a recording
let holdUntil = 0;           // ignore the board's settings from replies asked for before this

async function getJson(url, ms = 4000) {
  const stop = new AbortController();
  const timer = setTimeout(() => stop.abort(), ms);
  try { return await (await fetch(url, { signal: stop.signal })).json(); }
  finally { clearTimeout(timer); }
}

function showMode() {
  for (let i = 0; i < 3; i++) $("m" + i).classList.toggle("active", i === mode);
  $("heartCard").hidden = mode !== 0;
}
function setMode(m) { mode = m; showMode(); send("mode=" + m); }
function slide() {
  $("auto").checked = false;
  $("gainVal").innerText = $("gain").value;
  holdUntil = Date.now() + 2000;
}
function sendGain() { send($("auto").checked ? "auto=1" : "auto=0&gain=" + $("gain").value); }

// Sends only what changed, so it cannot undo a change made on another phone.
// If the board refuses, the next update puts the page back in step with it.
async function send(change) {
  holdUntil = Infinity;
  try { await getJson("/set?" + change); } catch (e) { console.log(e); }
  holdUntil = Date.now();
}
function showSettings(d) {
  mode = d.mode;
  $("auto").checked = !!d.auto;
  $("gain").value = d.gain;
  $("gainVal").innerText = d.gain;
  showMode();
}
function lockControls(on) {
  document.querySelectorAll(".ctl").forEach(e => e.disabled = on);
  $("recBtn").disabled = on;
}

function drawGraph(wmin, wmax) {
  canvas.width = canvas.clientWidth;
  canvas.height = 220;
  const w = canvas.width, h = canvas.height, n = wmax.length;
  ctx.strokeStyle = "#374151";
  ctx.lineWidth = 1;
  ctx.beginPath(); ctx.moveTo(0, h/2); ctx.lineTo(w, h/2); ctx.stroke();
  ctx.strokeStyle = "#22c55e";
  ctx.lineWidth = Math.max(1, w / n);
  ctx.beginPath();
  for (let i = 0; i < n; i++) {
    const x = i * w / (n - 1), top = h/2 - wmax[i] * h/2;
    ctx.moveTo(x, top);
    ctx.lineTo(x, Math.max(top + 1, h/2 - wmin[i] * h/2));
  }
  ctx.stroke();
}

function showHeart(d) {
  $("bpm").innerText = !d.mic ? "Microphone not detected - check the wiring" :
    d.bpm ? d.bpm + " BPM" : !d.ready ? "Listening..." : "No clear heartbeat";
  $("bpm").className = d.bpm ? "big" : "big none";
  $("quality").innerText = !d.mic || !d.ready ? "-" : d.quality >= 0.6 ? "Good" : d.quality >= 0.35 ? "Fair" : "Poor";
}
function showOffline() {
  $("bpm").innerText = "Not connected";
  $("bpm").className = "big none";
  $("quality").innerText = "-";
  $("waveLabel").innerText = "Not connected - check the ESP32-Mic WiFi";
  drawGraph([], []);
}

async function startRecording() {
  const status = $("recStatus");
  recording = true;
  lockControls(true);
  $("playback").hidden = true;
  $("player").pause();

  try {
    const info = await getJson("/record");
    if (!info.ok) throw new Error(info.error);

    const deadline = Date.now() + info.seconds * 1000 + 20000;
    let s = { state: "recording", progress: 0 };
    while (s.state === "recording") {
      status.innerText = "Recording... " + (info.seconds * (1 - s.progress)).toFixed(0) + " s left (keep still)";
      await sleep(300);
      try { s = await getJson("/status"); }
      catch (e) { if (Date.now() > deadline) throw new Error("lost connection to the stethoscope"); }
    }
    if (s.state !== "ready") throw new Error("the recording was lost");

    recId = Date.now();
    $("versions").hidden = !s.heart;
    $("download").href = "/recording.wav?t=" + recId;
    $("playback").hidden = false;
    await play(0, false);
    status.innerText = "Recorded " + info.seconds.toFixed(0) + " s";
  } catch (e) {
    status.innerText = "Error: " + e.message;
  }
  recording = false;
  lockControls(false);
}

// Loads the whole recording first, so phones can play and seek it
async function play(version, start = true) {
  const player = $("player");
  $("v0").classList.toggle("active", version === 0);
  $("v1").classList.toggle("active", version === 1);
  $("v0").disabled = $("v1").disabled = true;
  $("recStatus").innerText = "Loading recording...";
  loadingWav = true;
  try {
    const r = await fetch("/recording.wav?t=" + recId + (version ? "&speaker=1" : ""));
    if (!r.ok) throw new Error("recording not available");
    const blob = await r.blob();
    if (blobUrl) URL.revokeObjectURL(blobUrl);
    blobUrl = URL.createObjectURL(blob);
    player.src = blobUrl;
    $("recStatus").innerText = version ? "Phone speaker version" : "Original: use headphones";
    if (start) player.play().catch(() => {});
  } catch (e) {
    $("recStatus").innerText = "Error: " + e.message;
    if (!start) throw e;
  } finally {
    loadingWav = false;
    lastData = Date.now();
    $("v0").disabled = $("v1").disabled = false;
  }
}

async function updateData() {
  if (busy) return;
  busy = true;
  const asked = Date.now();
  try {
    const d = await getJson("/data");
    lastData = Date.now();
    if (asked > holdUntil) showSettings(d);
    if (!recording) lockControls(!!d.recording);
    showHeart(d);
    $("rms").innerText  = d.rms.toFixed(4);
    $("peak").innerText = d.peak.toFixed(4);
    $("db").innerText   = d.db.toFixed(1) + " dB";
    $("waveLabel").innerText = "Live Waveform (last " + (d.windowMs / 1000) + " s)";
    drawGraph(d.wmin, d.wmax);
  } catch (e) { console.log(e); }
  busy = false;
}

showMode();
setInterval(() => {
  if (!loadingWav && Date.now() - lastData > 3000) showOffline();
  updateData();
}, 200);
</script>

</body>
</html>
)rawliteral";
