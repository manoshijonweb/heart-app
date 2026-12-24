// ============================================================
//  ESP32-C3 + INMP441 Digital Stethoscope - heartbeat version
//
//  - Audio is captured in its own task, so the web page never causes gaps
//  - Heart (25-150 Hz), Lung (100-1000 Hz) and Wide (20-1500 Hz) filters
//  - Automatic gain that ignores knocks, or a manual gain slider
//  - Heart rate and signal quality
//  - Recording with headphone and phone speaker playback
//
//  Rough guide only, not a medical device.
//
//  Arduino IDE: board "ESP32C3 Dev Module", USB CDC On Boot: Enabled
// ============================================================

#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <ESP_I2S.h>
#include <driver/i2s_common.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <atomic>
#include "dsp.h"
#include "heart_rate.h"
#include "page.h"

// ---------------- WIFI ----------------
const char* ssid = "ESP32-Mic";
const char* password = "12345678";   // must be at least 8 characters

WebServer server(80);

// ---------------- I2S PINS ----------------
#define MIC_BCLK 4
#define MIC_WS   5
#define MIC_DOUT 6

I2SClass I2S;
bool i2sOK = false;

// ---------------- AUDIO SETTINGS ----------------
#define SAMPLE_RATE 16000            // mic sample rate
#define DECIMATE    4                // 16 kHz -> 4 kHz after filtering
#define OUT_RATE    (SAMPLE_RATE / DECIMATE)
#define BUFFER_SIZE 256              // mic samples per read
#define OUT_BLOCK   (BUFFER_SIZE / DECIMATE)

// ---------------- SHARED WITH THE WEB PAGE ----------------
// The capture task writes these and the web handlers read them.
// Hold the lock only while copying, never while sending.
SemaphoreHandle_t lock;

struct Settings {
  int   mode     = MODE_HEART;
  bool  autoGain = true;
  float gainDb   = 30.0f;            // 0..60, used when autoGain is off
};
Settings wanted;                     // set by the web page

#define WINDOW_MS   5000             // seconds of audio shown on the graph
#define WAVE_POINTS 400
#define SAMPLES_PER_POINT ((OUT_RATE / 1000) * WINDOW_MS / WAVE_POINTS)

float waveMin[WAVE_POINTS];
float waveMax[WAVE_POINTS];
int   waveHead = 0;

float rmsValue = 0, peakValue = 0;   // after gain
float micLevel = 0;                  // before gain
float gainNow  = 1;
HeartRate heart;
volatile bool micPresent = true;

volatile uint32_t dropped = 0;       // times the audio buffer overflowed
volatile uint32_t busyUs  = 0;       // time spent processing audio

// Results worked out in loop()
int   shownBpm = 0;
float shownQuality = 0;
bool  heartReady = false;            // false for the first 5 s of listening
int   cpuPercent = 0;

// ---------------- RECORDING ----------------
#define RECORD_SECONDS 20
#define SETTLE_SAMPLES (OUT_RATE / 2)    // skip 0.5 s: the button press shakes the mic
#define HEAP_SPARE     40000             // left free for WiFi and the web server

enum RecState { REC_IDLE, REC_RECORDING, REC_READY };
std::atomic<int> recState(REC_IDLE);

// While recording only the capture task touches these; otherwise only loop()
Recorder recorder;
uint8_t* recMem  = nullptr;
int      recSkip = 0;
int      recMode = MODE_HEART;
std::atomic<uint32_t> recProgress(0);

// ---------------- CAPTURE TASK ----------------

static bool IRAM_ATTR onAudioOverflow(i2s_chan_handle_t, i2s_event_data_t*, void*) {
  dropped = dropped + 1;
  return false;
}

void captureTask(void*) {

  static int32_t samples[BUFFER_SIZE];
  static Biquad aa1, aa2;            // anti-alias low-pass before 16 -> 4 kHz
  static BandFilter band;
  static AutoGain agc;
  static MicCheck mic;

  aa1.setLowPass(1500, SAMPLE_RATE, BUTTER_Q1);
  aa2.setLowPass(1500, SAMPLE_RATE, BUTTER_Q2);

  int   mode = -1, decim = 0, bucket = 0;
  float bMin = 0, bMax = 0;

  for(;;) {
    size_t bytes = I2S.readBytes((char*)samples, sizeof(samples));
    int count = bytes / sizeof(int32_t);
    if(count <= 0) { vTaskDelay(1); continue; }

    int64_t t0 = esp_timer_get_time();

    mic.push(samples, count);
    micPresent = mic.present;

    xSemaphoreTake(lock, portMAX_DELAY);
    Settings s = wanted;
    xSemaphoreGive(lock);

    bool modeChanged = (s.mode != mode);
    if(modeChanged) {
      mode = s.mode;
      band.configure((FilterMode)mode, OUT_RATE);
      agc.reset();
    }

    // Filter and drop to 4 kHz
    float y[OUT_BLOCK + 1];
    int n = 0;
    for(int i = 0; i < count; i++) {
      // INMP441: 24-bit audio in a 32-bit I2S word
      float x = (samples[i] >> 8) * (1.0f / 8388608.0f);
      x = aa2.process(aa1.process(x));
      if(++decim < DECIMATE) continue;
      decim = 0;
      y[n++] = band.process(x);
    }

    // Record the clean sound, before any gain
    if(recState.load() == REC_RECORDING) {
      bool full = false;
      for(int i = 0; i < n && !full; i++) {
        if(recSkip > 0) { recSkip--; continue; }
        full = !recorder.push(y[i]);
      }
      recProgress = recorder.size();
      if(full) {
        recorder.finish();
        recState = REC_READY;
      }
    }

    float gain = agc.update(y, n);
    if(!s.autoGain) gain = powf(10.0f, s.gainDb / 20.0f);

    xSemaphoreTake(lock, portMAX_DELAY);

    if(modeChanged) heart.reset();

    float peak = 0, sum = 0, raw = 0;
    for(int i = 0; i < n; i++) {
      if(mode == MODE_HEART) heart.push(y[i]);

      float a = fabsf(y[i]);
      if(a > raw) raw = a;

      float d = softLimit(y[i] * gain);
      a = fabsf(d);
      if(a > peak) peak = a;
      sum += d * d;

      if(bucket == 0) { bMin = d; bMax = d; }
      else {
        if(d < bMin) bMin = d;
        if(d > bMax) bMax = d;
      }
      if(++bucket >= SAMPLES_PER_POINT) {
        waveMin[waveHead] = bMin;
        waveMax[waveHead] = bMax;
        waveHead = (waveHead + 1) % WAVE_POINTS;
        bucket = 0;
      }
    }
    if(n > 0) {
      rmsValue  = sqrtf(sum / n);
      peakValue = peak;
      micLevel  = raw;
      gainNow   = gain;
    }

    xSemaphoreGive(lock);

    busyUs = busyUs + (uint32_t)(esp_timer_get_time() - t0);
  }
}

// ---------------- WEB HANDLERS ----------------

static float toDb(float v) { return v > 0.000001f ? 20.0f * log10f(v) : -120.0f; }

void sendJson(const String& json) { server.send(200, "application/json", json); }
void sendError(const char* why) { sendJson(String("{\"ok\":false,\"error\":\"") + why + "\"}"); }

void handleRoot() { server.send_P(200, "text/html", webpage); }

void handleData() {

  static float mn[WAVE_POINTS], mx[WAVE_POINTS];

  xSemaphoreTake(lock, portMAX_DELAY);
  int first = WAVE_POINTS - waveHead;
  memcpy(mn, waveMin + waveHead, first * sizeof(float));
  memcpy(mn + first, waveMin, waveHead * sizeof(float));
  memcpy(mx, waveMax + waveHead, first * sizeof(float));
  memcpy(mx + first, waveMax, waveHead * sizeof(float));
  float rms = rmsValue, peak = peakValue, gain = gainNow;
  Settings s = wanted;
  xSemaphoreGive(lock);

  String json;
  json.reserve(WAVE_POINTS * 2 * 7 + 300);

  json  = "{\"rms\":";       json += String(rms, 4);
  json += ",\"peak\":";      json += String(peak, 4);
  json += ",\"db\":";        json += String(toDb(rms), 1);
  json += ",\"mode\":";      json += s.mode;
  json += ",\"auto\":";      json += s.autoGain ? 1 : 0;
  json += ",\"gain\":";      json += (int)lroundf(toDb(gain));
  json += ",\"bpm\":";       json += shownBpm;
  json += ",\"quality\":";   json += String(shownQuality, 2);
  json += ",\"mic\":";       json += (i2sOK && micPresent) ? 1 : 0;
  json += ",\"ready\":";     json += heartReady ? 1 : 0;
  json += ",\"dropped\":";   json += (uint32_t)dropped;
  json += ",\"cpu\":";       json += cpuPercent;
  json += ",\"recording\":"; json += recState.load() == REC_RECORDING ? 1 : 0;
  json += ",\"windowMs\":";  json += WINDOW_MS;

  for(int k = 0; k < 2; k++) {
    json += k ? "],\"wmin\":[" : ",\"wmax\":[";
    const float* v = k ? mn : mx;
    for(int i = 0; i < WAVE_POINTS; i++) {
      if(i) json += ',';
      json += String(v[i], 3);
    }
  }
  json += "]}";
  sendJson(json);
}

// /set?mode=0|1|2&gain=0..60&auto=0|1
void handleSet() {

  if(recState.load() == REC_RECORDING) { sendError("recording"); return; }

  xSemaphoreTake(lock, portMAX_DELAY);
  Settings s = wanted;
  xSemaphoreGive(lock);

  if(server.hasArg("mode")) {
    int m = server.arg("mode").toInt();
    if(m >= MODE_HEART && m <= MODE_WIDE) s.mode = m;
  }
  if(server.hasArg("gain")) {
    float g = server.arg("gain").toFloat();
    if(!(g > 0)) g = 0;
    if(g > 60)   g = 60;
    s.gainDb = g;
  }
  if(server.hasArg("auto")) s.autoGain = server.arg("auto").toInt() != 0;

  xSemaphoreTake(lock, portMAX_DELAY);
  wanted = s;
  xSemaphoreGive(lock);

  Serial.printf("Settings: mode=%d auto=%d gain=%.0f dB\n", s.mode, s.autoGain, s.gainDb);
  sendJson("{\"ok\":true}");
}

void handleRecord() {

  if(!i2sOK) { sendError("microphone interface not running"); return; }
  if(recState.load() == REC_RECORDING) { sendError("already recording"); return; }

  recState = REC_IDLE;
  free(recMem);
  recMem = nullptr;

  // Use what fits, in whole blocks. Each block also needs one byte for its scale.
  size_t blocks  = (size_t)OUT_RATE * RECORD_SECONDS / Recorder::BLOCK;
  size_t perBlock = Recorder::BLOCK * sizeof(int16_t) + 1;
  size_t largest = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
  size_t total   = heap_caps_get_free_size(MALLOC_CAP_8BIT);
  size_t room    = total > HEAP_SPARE ? total - HEAP_SPARE : 0;
  if(room > largest) room = largest;
  if(blocks > room / perBlock) blocks = room / perBlock;

  size_t cap = blocks * Recorder::BLOCK;
  if(cap < OUT_RATE) { sendError("not enough memory"); return; }

  recMem = (uint8_t*)malloc(blocks * perBlock);
  if(!recMem) { sendError("not enough memory"); return; }

  recorder.begin((int16_t*)recMem, recMem + cap * sizeof(int16_t), cap);
  recSkip = SETTLE_SAMPLES;
  recMode = wanted.mode;             // only loop() writes it, so no lock needed
  recProgress = 0;

  float seconds = (float)cap / OUT_RATE;
  Serial.printf("Recording %.1f s\n", seconds);
  recState = REC_RECORDING;

  sendJson("{\"ok\":true,\"seconds\":" + String(seconds, 2) + "}");
}

void handleStatus() {
  int st = recState.load();
  float p = st == REC_READY ? 1.0f :
            st == REC_RECORDING ? (float)recProgress.load() / recorder.capacity : 0.0f;
  String json = "{\"state\":\"";
  json += st == REC_RECORDING ? "recording" : st == REC_READY ? "ready" : "idle";
  json += "\",\"progress\":" + String(p, 3);
  json += ",\"heart\":";
  json += recMode == MODE_HEART ? 1 : 0;
  json += "}";
  sendJson(json);
}

static void put32(uint8_t* p, uint32_t v) { p[0]=v; p[1]=v>>8; p[2]=v>>16; p[3]=v>>24; }
static void put16(uint8_t* p, uint16_t v) { p[0]=v; p[1]=v>>8; }

// /recording.wav           the original sound
// /recording.wav?speaker=1 shifted up so phone speakers can play it (heart only)
void handleWav() {

  if(recState.load() != REC_READY || !recMem) {
    server.send(404, "text/plain", "No recording yet");
    return;
  }

  bool speaker = server.arg("speaker") == "1" && recMode == MODE_HEART;

  // Stored at 4 kHz, sent as 16 kHz because some phones refuse lower rates
  size_t count = recorder.size();
  uint32_t dataBytes = count * DECIMATE * sizeof(int16_t);

  uint8_t h[44];
  memcpy(h, "RIFF", 4);    put32(h+4, 36 + dataBytes);
  memcpy(h+8, "WAVEfmt ", 8);
  put32(h+16, 16);                    // fmt chunk size
  put16(h+20, 1);                     // PCM
  put16(h+22, 1);                     // mono
  put32(h+24, SAMPLE_RATE);
  put32(h+28, SAMPLE_RATE * 2);       // byte rate
  put16(h+32, 2);                     // block align
  put16(h+34, 16);                    // bits per sample
  memcpy(h+36, "data", 4); put32(h+40, dataBytes);

  server.sendHeader("Content-Disposition", "inline; filename=heartbeat.wav");
  server.sendHeader("Cache-Control", "no-store");
  server.setContentLength(sizeof(h) + dataBytes);
  server.send(200, "audio/wav", "");
  server.sendContent((const char*)h, sizeof(h));

  static int16_t out[1024];
  int o = 0;
  SpeakerShift shift;
  float gain = recorder.playbackGain();
  float a = softLimit(recorder.at(0) * gain);

  for(size_t i = 0; i < count; i++) {
    float b = (i + 1 < count) ? softLimit(recorder.at(i + 1) * gain) : a;
    float step = (b - a) * (1.0f / DECIMATE), v = a;

    for(int k = 0; k < DECIMATE; k++) {
      float w = speaker ? softLimit(1.5f * shift.process(v)) : v;
      out[o++] = (int16_t)(w * 32767.0f);
      v += step;

      if(o == 1024) {
        if(!server.client().connected()) return;
        server.sendContent((const char*)out, sizeof(out));
        o = 0;
      }
    }
    a = b;
  }

  if(o > 0) server.sendContent((const char*)out, o * sizeof(int16_t));
}

// ---------------- SETUP ----------------

void setup() {

  Serial.begin(115200);
  delay(1500);

  Serial.println();
  Serial.println("ESP32-C3 INMP441 Stethoscope - heartbeat version");

  lock = xSemaphoreCreateMutex();

  // ---------- Start WiFi AP ----------
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  delay(200);

  WiFi.mode(WIFI_AP);
  delay(100);

  // FIX for ESP32-C3 Super Mini: lower TX power so the AP is visible
  WiFi.setTxPower(WIFI_POWER_8_5dBm);
  bool apStarted = WiFi.softAP(ssid, password, 6, false, 4);
  WiFi.setTxPower(WIFI_POWER_8_5dBm);

  if(apStarted) {
    Serial.printf("WiFi AP Started, SSID: %s, IP: ", ssid);
    Serial.println(WiFi.softAPIP());
  } else {
    Serial.println("WiFi AP Failed");
  }

  // ---------- Microphone ----------
  I2S.setPins(MIC_BCLK, MIC_WS, -1, MIC_DOUT);
  i2sOK = I2S.begin(I2S_MODE_STD, SAMPLE_RATE, I2S_DATA_BIT_WIDTH_32BIT,
                    I2S_SLOT_MODE_MONO, I2S_STD_SLOT_LEFT);
  Serial.println(i2sOK ? "I2S Started Successfully" : "I2S Initialization Failed");

  if(i2sOK) {
    // Count lost audio. The callback can only be added while the channel is stopped.
    i2s_chan_handle_t rx = I2S.rxChan();
    i2s_event_callbacks_t cb = {};
    cb.on_recv_q_ovf = onAudioOverflow;
    i2s_channel_disable(rx);
    esp_err_t err = i2s_channel_register_event_callback(rx, &cb, nullptr);
    i2s_channel_enable(rx);
    if(err != ESP_OK) Serial.printf("Lost-audio counter unavailable: %d\n", err);

    // Above loop() (1) so web requests cannot delay it, below WiFi (23)
    if(xTaskCreate(captureTask, "capture", 6144, nullptr, 10, nullptr) != pdPASS) {
      Serial.println("Capture task failed to start");
      i2sOK = false;
    }
  }

  // ---------- Web server ----------
  server.on("/", handleRoot);
  server.on("/data", handleData);
  server.on("/set", handleSet);
  server.on("/record", handleRecord);
  server.on("/status", handleStatus);
  server.on("/recording.wav", handleWav);
  server.begin();

  Serial.println("Web Server Started");
  Serial.println("Open http://192.168.4.1");
}

// ---------------- LOOP ----------------

void loop() {

  static uint32_t lastBeat = 0, lastPrint = 0, lastBusy = 0;
  static int lastRec = REC_IDLE;

  server.handleClient();

  uint32_t now = millis();

  if(now - lastBeat >= 1000) {
    lastBeat = now;
    static HeartRate snapshot;
    xSemaphoreTake(lock, portMAX_DELAY);
    snapshot = heart;
    xSemaphoreGive(lock);
    snapshot.compute();              // bpm is 0 when there is no clear beat
    shownBpm = snapshot.bpm;
    shownQuality = snapshot.quality;
    heartReady = snapshot.ready();
  }

  int st = recState.load();
  if(st != lastRec) {
    if(st == REC_READY) Serial.printf("Recording done: %u samples\n", (unsigned)recorder.size());
    lastRec = st;
  }

  if(now - lastPrint >= 5000) {
    uint32_t b = busyUs;
    cpuPercent = (b - lastBusy) / ((now - lastPrint) * 10);
    lastBusy = b;
    lastPrint = now;
    if(!micPresent) Serial.println("Microphone not detected - check the wiring");
    Serial.printf("cpu=%d%% dropped=%u heap=%u bpm=%d quality=%.2f level=%.0fdB gain=%.0fdB\n",
                  cpuPercent, (unsigned)dropped, (unsigned)ESP.getFreeHeap(),
                  shownBpm, shownQuality, toDb(micLevel), toDb(gainNow));
  }

  delay(1);
}
