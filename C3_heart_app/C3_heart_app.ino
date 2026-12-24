// ============================================================
//  ESP32-C3 + MAX9814 Heart App
//
//  A stethoscope with a web app that shows which sounds are the heartbeat
//  (lub and dub) and which are noise.
//
//  Wiring:  MAX9814 OUT -> GPIO 4,  VDD -> 3.3V,  GND -> GND
//           GAIN pin: not connected = loudest (60 dB), GND = 50 dB, 3.3V = 40 dB
//
//  Arduino IDE: board "ESP32C3 Dev Module", USB CDC On Boot: Enabled
//  Phone: join the WiFi below, then open http://192.168.4.1
//
//  Rough guide only, not a medical device.
//
//  sound.h     filters, noise reduction, recording     (tested on a PC,
//  heart.h     finds the beat, the lub and the dub      see tests/heart_app)
//  pipeline.h  puts them together
//  page.h      the web app
// ============================================================

#include <Arduino.h>
#include <WiFi.h>
#include <driver/gpio.h>
#include <esp_adc/adc_continuous.h>
#include <esp_heap_caps.h>
#include <esp_http_server.h>
#include <esp_random.h>
#include <esp_timer.h>
#include <lwip/sockets.h>
#include "page.h"
#include "pipeline.h"

// ---------------- WIFI ----------------
const char* ssid = "ESP32-Mic";
const char* password = "12345678";   // must be at least 8 characters

// ---------------- MICROPHONE ----------------
#define MIC_PIN   4                  // GPIO 0 to 4 only: these can measure voltage while WiFi is on
#define ADC_RATE  32000              // readings per second
#define ADC_FRAME 1024               // bytes per interrupt: 256 readings, 8 ms

adc_continuous_handle_t adc = nullptr;
bool micRunning = false;

// ---------------- SHARED ----------------
Pipeline pipeline;                   // owned by the capture task
Settings wanted;                     // written by requests, copied by the capture task every few ms

volatile uint32_t lost   = 0;        // times sound was dropped because the chip was too busy
volatile uint32_t busyUs = 0;        // time spent processing sound
int cpuPercent = 0;
uint32_t bootId = 0;                 // lets the page notice a restart

// The last look for a heartbeat. loop() writes it, requests read it.
struct Look {
  int        bpm = 0, count = 0;
  Verdict    verdict = NO_BEAT;
  float      quality = 0, contrast = 0, period = 0, gap = 0;
  uint32_t   from = 0;
  bool       ready = false;
  HeartSound sounds[HeartFinder::MAX_SOUNDS];
};
Look look;
SemaphoreHandle_t lookLock;          // held only while copying
SemaphoreHandle_t requestLock;       // one request at a time, from WiFi or USB

// ---------------- RECORDING ----------------
#define MAX_SECONDS 20
#define HEAP_SPARE  40000            // left free for WiFi and the web server

enum RecState { REC_NONE, REC_BUSY, REC_READY };
volatile int recState = REC_NONE;
uint8_t* recMem = nullptr;
uint32_t recId = 0;
int      recMode = LISTEN_HEART;
SoundLog recSounds;                  // the lubs and dubs of the recording

struct Request;                      // Arduino needs to know this name early

// ---------------- CAPTURE ----------------

static bool IRAM_ATTR onLostSound(adc_continuous_handle_t, const adc_continuous_evt_data_t*, void*) {
  lost = lost + 1;
  return false;
}

bool startMic() {
  adc_continuous_handle_cfg_t buffers = {};
  buffers.max_store_buf_size = 8192;                       // 64 ms
  buffers.conv_frame_size = ADC_FRAME;
  if(adc_continuous_new_handle(&buffers, &adc) != ESP_OK) return false;

  adc_digi_pattern_config_t pin = {};
  pin.atten = ADC_ATTEN_DB_12;
  pin.channel = MIC_PIN;                                   // on this chip, channel n is GPIO n
  pin.unit = ADC_UNIT_1;
  pin.bit_width = SOC_ADC_DIGI_MAX_BITWIDTH;

  adc_continuous_config_t cfg = {};
  cfg.pattern_num = 1;
  cfg.adc_pattern = &pin;
  cfg.sample_freq_hz = ADC_RATE;
  cfg.conv_mode = ADC_CONV_SINGLE_UNIT_1;
  cfg.format = ADC_DIGI_OUTPUT_FORMAT_TYPE2;
  if(adc_continuous_config(adc, &cfg) != ESP_OK) return false;

  adc_continuous_evt_cbs_t events = {};
  events.on_pool_ovf = onLostSound;
  adc_continuous_register_event_callbacks(adc, &events, nullptr);

  // The mic easily overpowers this weak pull-down. Without a mic the pin
  // reads 0 V, which is how the app knows it is unplugged.
  gpio_set_pull_mode((gpio_num_t)MIC_PIN, GPIO_PULLDOWN_ONLY);

  return adc_continuous_start(adc) == ESP_OK;
}

void captureTask(void*) {
  static uint8_t  raw[ADC_FRAME * 2];
  static uint16_t counts[sizeof(raw) / SOC_ADC_DIGI_RESULT_BYTES];

  for(;;) {
    uint32_t got = 0;
    if(adc_continuous_read(adc, raw, sizeof(raw), &got, 100) != ESP_OK || got == 0) { vTaskDelay(1); continue; }

    int64_t t0 = esp_timer_get_time();
    int n = 0;
    for(uint32_t i = 0; i + SOC_ADC_DIGI_RESULT_BYTES <= got; i += SOC_ADC_DIGI_RESULT_BYTES)
      counts[n++] = ((adc_digi_output_data_t*)(raw + i))->type2.data;

    pipeline.configure(wanted);
    pipeline.feed(counts, n);
    busyUs = busyUs + (uint32_t)(esp_timer_get_time() - t0);
  }
}

// ---------------- REQUESTS ----------------
// The page talks to the board over WiFi. The same requests also work over the
// USB cable, as a line of text such as "GET /live?since=0". That is how the app
// is tested from a PC: see tests/heart_app/usb_bridge.py

struct Request {
  httpd_req_t* http = nullptr;       // null when it came over USB
  char query[96] = "";
  bool failed = false;               // the phone went away before the answer was finished

  long number(const char* name, long fallback) const {
    char v[16];
    return httpd_query_key_value(query, name, v, sizeof(v)) == ESP_OK ? atol(v) : fallback;
  }

  // One complete answer
  void send(const char* type, const char* data, size_t n, bool found = true) {
    if(!http) { begin(type, n, found); write(data, n); return; }
    head(type, found);
    failed = httpd_resp_send(http, data, n) != ESP_OK;
  }

  // An answer sent in pieces, n bytes in total
  void begin(const char* type, size_t n, bool found = true) {
    if(http) { head(type, found); return; }
    Serial.printf("\n@@%d %u %s\n", found ? 200 : 404, (unsigned)n, type);
  }
  bool write(const void* data, size_t n) {
    if(http) { failed = httpd_resp_send_chunk(http, (const char*)data, n) != ESP_OK; return !failed; }
    const uint8_t* p = (const uint8_t*)data;
    uint32_t t0 = millis();
    while(n > 0) {
      size_t k = Serial.write(p, n);
      p += k; n -= k;
      if(k) t0 = millis();
      else if(millis() - t0 > 1000) return false;
      else delay(1);
    }
    return true;
  }
  void end() { if(http) httpd_resp_send_chunk(http, nullptr, 0); }

private:
  void head(const char* type, bool found) {
    if(!found) httpd_resp_set_status(http, "404 Not Found");
    httpd_resp_set_type(http, type);
    httpd_resp_set_hdr(http, "Cache-Control", "no-store");
  }
};

// Text for the answers. Shared, so only used while holding requestLock.
static char text[5200];
static size_t textLen = 0;

void add(const char* format, ...) {
  va_list args;
  va_start(args, format);
  int n = vsnprintf(text + textLen, sizeof(text) - textLen, format, args);
  va_end(args);
  if(n > 0) textLen = min(textLen + n, sizeof(text) - 1);
}

void sendText(Request& r) { r.send("application/json", text, textLen); }

void sendError(Request& r, const char* why) {
  textLen = 0;
  add("{\"ok\":false,\"error\":\"%s\"}", why);
  sendText(r);
}

static float toDb(float v) { return v > 0.00001f ? 20.0f * log10f(v) : -100.0f; }

// Most memory one recording can use, in blocks of 64 samples. Each block also
// needs one byte for its scale.
static const size_t PER_BLOCK = Recorder::BLOCK * sizeof(int16_t) + 1;
size_t blocksThatFit() {
  size_t largest = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
  size_t total   = heap_caps_get_free_size(MALLOC_CAP_8BIT);
  size_t room    = total > HEAP_SPARE ? total - HEAP_SPARE : 0;
  if(room > largest) room = largest;
  size_t most = (size_t)SOUND_RATE * MAX_SECONDS / Recorder::BLOCK;
  return min(room / PER_BLOCK, most);
}
int secondsThatFit() { return blocksThatFit() * Recorder::BLOCK / SOUND_RATE; }

// The longest recording to offer. Free memory dips for a moment whenever data
// goes to a phone, so only a dip that lasts 3 seconds counts.
int longestRecording() {
  static int longest = 0;
  static uint32_t goodAt = 0;
  if(!recMem) {
    int fit = secondsThatFit();
    if(fit >= longest || millis() - goodAt > 3000) { longest = fit; goodAt = millis(); }
  }
  return longest;
}

// /live?since=N   everything the page needs, with the trace from point N on
void answerLive(Request& r) {
  const uint32_t MOST = 250;                               // points per answer: 2.5 s
  uint32_t now = pipeline.points;
  uint32_t first = (uint32_t)r.number("since", -1);
  if(first > now || now - first > 1000) first = now > 1000 ? now - 1000 : 0;    // new, or away too long: all we still have
  uint32_t last = min(now, first + MOST);

  static Look l;
  xSemaphoreTake(lookLock, portMAX_DELAY);
  l = look;
  xSemaphoreGive(lookLock);
  Settings s = wanted;

  int longest = longestRecording();
  int state = recState;
  float progress = state == REC_READY ? 1 : state == REC_BUSY && pipeline.recorder.capacity ? (float)pipeline.recorder.size() / pipeline.recorder.capacity : 0;

  textLen = 0;
  add("{\"boot\":%lu,\"now\":%lu,\"first\":%lu,\"lo\":[", (unsigned long)bootId, (unsigned long)now, (unsigned long)first);
  for(uint32_t p = first; p < last; p++) add(p == first ? "%d" : ",%d", pipeline.low(p));
  add("],\"hi\":[");
  for(uint32_t p = first; p < last; p++) add(p == first ? "%d" : ",%d", pipeline.high(p));

  add("],\"ready\":%d,\"verdict\":%d,\"bpm\":%d,\"quality\":%d,\"contrast\":%.1f,\"period\":%.1f,\"gap\":%.1f,\"from\":%lu,\"sounds\":[",
      l.ready, l.verdict, l.bpm, (int)(l.quality * 100), l.contrast, l.period, l.gap, (unsigned long)l.from);
  for(int i = 0; i < l.count; i++) {
    const HeartSound& h = l.sounds[i];
    add("%s[%lu,%lu,%lu,%d,%d]", i ? "," : "", (unsigned long)(h.start - l.from), (unsigned long)(h.at - l.from), (unsigned long)(h.end - l.from), h.kind, h.level);
  }

  add("],\"mic\":%d,\"clip\":%d,\"faint\":%d,\"level\":%.1f,\"rms\":%.4f,\"peak\":%.4f",
      micRunning && pipeline.mic.present, pipeline.mic.clipping, pipeline.mic.faint, toDb(pipeline.level), pipeline.rms, pipeline.peak);
  add(",\"mode\":%d,\"top\":%d,\"hum\":%d,\"quiet\":%d,\"auto\":%d,\"gain\":%d",
      s.mode, s.top, s.hum, s.quiet, s.autoGain, s.autoGain ? (int)lroundf(toDb(pipeline.gainNow)) : s.gainDb);
  add(",\"rec\":{\"state\":%d,\"id\":%lu,\"progress\":%.3f,\"seconds\":%.1f},\"longest\":%d,\"lost\":%lu,\"cpu\":%d}",
      state, (unsigned long)recId, progress, state ? (float)pipeline.recorder.capacity / SOUND_RATE : 0.0f, longest, (unsigned long)lost, cpuPercent);
  sendText(r);
}

// /set?mode=0..2&top=100|200|400&hum=0|1&quiet=0..3&auto=0|1&gain=0..60
void answerSet(Request& r) {
  if(recState == REC_BUSY) { sendError(r, "recording"); return; }
  Settings s = wanted;
  s.mode     = constrain(r.number("mode", s.mode), 0, 2);
  int top    = r.number("top", s.top);
  if(top == 100 || top == 200 || top == 400) s.top = top;
  s.hum      = r.number("hum", s.hum) != 0;
  s.quiet    = constrain(r.number("quiet", s.quiet), 0, 3);
  s.autoGain = r.number("auto", s.autoGain) != 0;
  s.gainDb   = constrain(r.number("gain", s.gainDb), 0, 60);
  wanted = s;
  textLen = 0;
  add("{\"ok\":true}");
  sendText(r);
}

// /record?sec=N
void answerRecord(Request& r) {
  if(!micRunning) { sendError(r, "the microphone is not running"); return; }
  if(recState == REC_BUSY) { sendError(r, "already recording"); return; }

  recState = REC_NONE;
  free(recMem);
  recMem = nullptr;

  int seconds = constrain(r.number("sec", 10), 1, MAX_SECONDS);
  seconds = min(seconds, max(longestRecording(), 1));      // whole seconds, as the page's button says
  uint32_t asked = millis();
  while(secondsThatFit() < seconds && millis() - asked < 1000) delay(10);       // let a dip in memory pass
  int fit = secondsThatFit();
  size_t blocks = (size_t)min(seconds, fit) * SOUND_RATE / Recorder::BLOCK + 1;
  blocks = min(blocks, blocksThatFit());
  size_t samples = blocks * Recorder::BLOCK;
  if(samples >= (size_t)SOUND_RATE) recMem = (uint8_t*)malloc(blocks * PER_BLOCK + 1);
  if(!recMem) { sendError(r, "not enough memory"); return; }

  recSounds.clear();
  recMode = wanted.mode;
  recId++;
  pipeline.startRecording((int16_t*)recMem, recMem + samples * sizeof(int16_t), samples);
  recState = REC_BUSY;

  textLen = 0;
  add("{\"ok\":true,\"id\":%lu,\"seconds\":%.1f}", (unsigned long)recId, (float)samples / SOUND_RATE);
  sendText(r);
}

// /recording.json   length, loudness, and where each lub and dub is (in ms)
void answerRecordingInfo(Request& r) {
  if(recState != REC_READY) { sendError(r, "no recording"); return; }
  textLen = 0;
  add("{\"ok\":true,\"id\":%lu,\"rate\":%d,\"seconds\":%.2f,\"volts\":%.6f,\"mode\":%d,\"sounds\":[",
      (unsigned long)recId, SOUND_RATE, (float)pipeline.recorder.size() / SOUND_RATE, pipeline.recorder.top(), recMode);
  long start = pipeline.recordStart, end = start + pipeline.recorder.size() / Pipeline::PER_POINT;
  bool any = false;
  for(int i = 0; i < recSounds.n; i++) {
    const HeartSound& h = recSounds.s[i];
    if((long)h.at < start || (long)h.at >= end) continue;
    add("%s[%ld,%ld,%ld,%d]", any ? "," : "", max(0L, (long)h.start - start) * 10, ((long)h.at - start) * 10, ((long)h.end - start) * 10, h.kind);
    any = true;
  }
  add("]}");
  sendText(r);
}

static void put32(uint8_t* p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
static void put16(uint8_t* p, uint16_t v) { p[0] = v; p[1] = v >> 8; }

// /recording.wav   the clean sound at 4 kHz, scaled so its loudest moment just
// fits. The page sets the volume and makes the versions people listen to.
void answerRecordingSound(Request& r) {
  if(recState != REC_READY) { r.send("text/plain", "No recording yet", 16, false); return; }

  size_t count = pipeline.recorder.size();
  uint32_t bytes = count * sizeof(int16_t);
  uint8_t h[44];
  memcpy(h, "RIFF", 4);              put32(h + 4, 36 + bytes);
  memcpy(h + 8, "WAVEfmt ", 8);      put32(h + 16, 16);
  put16(h + 20, 1);                  put16(h + 22, 1);               // PCM, mono
  put32(h + 24, SOUND_RATE);         put32(h + 28, SOUND_RATE * 2);
  put16(h + 32, 2);                  put16(h + 34, 16);
  memcpy(h + 36, "data", 4);         put32(h + 40, bytes);

  r.begin("audio/wav", sizeof(h) + bytes);
  if(!r.write(h, sizeof(h))) return;
  static int16_t out[1024];
  float k = 32767.0f / pipeline.recorder.top();
  for(size_t i = 0; i < count; ) {
    int n = 0;
    while(n < 1024 && i < count) {
      float v = pipeline.recorder.at(i++) * k;             // on its own line: constrain() reads its value more than once
      out[n++] = (int16_t)constrain(v, -32767.0f, 32767.0f);
    }
    if(!r.write(out, n * sizeof(int16_t))) return;
  }
  r.end();
}

void answer(Request& r, const char* path) {
  xSemaphoreTake(requestLock, portMAX_DELAY);
  if(!strcmp(path, "/"))                    r.send("text/html; charset=utf-8", webpage, sizeof(webpage) - 1);
  else if(!strcmp(path, "/live"))           answerLive(r);
  else if(!strcmp(path, "/set"))            answerSet(r);
  else if(!strcmp(path, "/record"))         answerRecord(r);
  else if(!strcmp(path, "/recording.json")) answerRecordingInfo(r);
  else if(!strcmp(path, "/recording.wav"))  answerRecordingSound(r);
  else                                      r.send("text/plain", "Not found", 9, false);
  xSemaphoreGive(requestLock);
}

esp_err_t onWifiRequest(httpd_req_t* req) {
  Request r;
  r.http = req;
  httpd_req_get_url_query_str(req, r.query, sizeof(r.query));
  char path[32];
  strlcpy(path, req->uri, sizeof(path));
  path[strcspn(path, "?")] = 0;
  answer(r, path);
  return r.failed ? ESP_FAIL : ESP_OK;                     // ESP_FAIL closes the connection
}

// Send small answers at once, without waiting for the phone to confirm the last one
esp_err_t onConnect(httpd_handle_t, int socket) {
  int on = 1;
  setsockopt(socket, IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on));
  return ESP_OK;
}

// This server keeps connections open and serves several phones at once
bool startServer() {
  httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
  cfg.stack_size = 6144;
  cfg.max_req_hdr_len = 2048;                              // some phone browsers send long headers
  cfg.open_fn = onConnect;
  cfg.lru_purge_enable = true;                             // a phone that left makes room for a new one
  cfg.uri_match_fn = httpd_uri_match_wildcard;
  httpd_handle_t server = nullptr;
  if(httpd_start(&server, &cfg) != ESP_OK) return false;
  httpd_uri_t all = {};
  all.uri = "/*";
  all.method = HTTP_GET;
  all.handler = onWifiRequest;
  return httpd_register_uri_handler(server, &all) == ESP_OK;
}

void checkUsb() {
  static char line[128];
  static size_t n = 0;
  while(Serial.available()) {
    char c = Serial.read();
    if(c != '\n') { if(n < sizeof(line) - 1) line[n++] = c; continue; }
    line[n] = 0;
    n = 0;
    line[strcspn(line, "\r")] = 0;
    if(strncmp(line, "GET /", 5)) continue;
    Request r;
    char* q = strchr(line, '?');
    if(q) { *q = 0; strlcpy(r.query, q + 1, sizeof(r.query)); }
    answer(r, line + 4);
  }
}

// ---------------- SETUP ----------------

void setup() {

  Serial.setTxBufferSize(2048);
  Serial.begin(115200);
  delay(1000);

  Serial.println();
  Serial.println("ESP32-C3 + MAX9814 Heart App");

  lookLock = xSemaphoreCreateMutex();
  requestLock = xSemaphoreCreateMutex();

  // ---------- WiFi ----------
  WiFi.mode(WIFI_AP);
  // ESP32-C3 Super Mini: lower power, otherwise phones cannot see the network
  WiFi.setTxPower(WIFI_POWER_8_5dBm);
  bool ap = WiFi.softAP(ssid, password, 6, false, 4);
  WiFi.setTxPower(WIFI_POWER_8_5dBm);
  if(ap) { Serial.printf("WiFi started: %s, IP: ", ssid); Serial.println(WiFi.softAPIP()); }
  else   Serial.println("WiFi failed to start");
  bootId = esp_random() & 0x7fffffff;                      // truly random once WiFi is on

  // ---------- Microphone ----------
  pipeline.begin();
  micRunning = startMic();
  // Above the network code (18) and below WiFi itself (23), so that sending a
  // page or a recording cannot cause gaps in the sound
  if(micRunning) micRunning = xTaskCreate(captureTask, "capture", 6144, nullptr, 19, nullptr) == pdPASS;
  Serial.println(micRunning ? "Microphone started" : "Microphone failed to start");

  // ---------- Web app ----------
  Serial.println(startServer() ? "Web app started: http://192.168.4.1" : "Web app failed to start");
}

// ---------------- LOOP ----------------

// Twice a second: look for the heartbeat in the last 8 seconds
void lookForHeartbeat() {
  static BeatLock shown;
  HeartFinder& h = pipeline.heart;

  h.analyze();
  if(!pipeline.mic.present) shown = BeatLock();
  else shown.update(h.bpm, h.verdict, h.quality);
  bool sure = shown.bpm > 0 && h.count > 0;

  xSemaphoreTake(lookLock, portMAX_DELAY);
  look.ready    = h.ready();
  look.bpm      = shown.bpm;
  look.verdict  = shown.verdict;
  look.quality  = h.quality;
  look.contrast = h.contrast;
  if(sure) { look.period = h.period; if(h.gap > 0) look.gap = h.gap; }
  look.from     = h.from;
  look.count    = sure ? h.count : 0;
  if(sure) memcpy(look.sounds, h.sounds, h.count * sizeof(HeartSound));
  xSemaphoreGive(lookLock);

  if(recState == REC_BUSY) {
    if(sure) recSounds.merge(h.sounds, h.count, h.from);
    // Wait 1.5 s after the end, so the last beats are found too
    uint32_t end = pipeline.recordStart + pipeline.recorder.capacity / Pipeline::PER_POINT;
    if(!pipeline.recording && pipeline.points > end + 150) recState = REC_READY;
  }
}

void loop() {
  static uint32_t lastLook = 0, lastPrint = 0, lastBusy = 0;

  checkUsb();
  uint32_t now = millis();

  if(now - lastLook >= 500) {
    lastLook = now;
    lookForHeartbeat();
  }

  if(now - lastPrint >= 5000) {
    uint32_t b = busyUs;
    cpuPercent = (b - lastBusy) / ((now - lastPrint) * 10);
    lastBusy = b;
    lastPrint = now;
    static const char* const WORDS[] = {"no heartbeat", "steady beat", "heartbeat"};
    if(!pipeline.mic.present) Serial.println("Microphone not detected: check OUT to GPIO 4, VDD to 3.3V, GND to GND");
    Serial.printf("%s bpm=%d quality=%.2f contrast=%.1f level=%.0fdB%s cpu=%d%% lost=%lu heap=%lu\n",
                  WORDS[look.verdict], look.bpm, look.quality, look.contrast, toDb(pipeline.level),
                  pipeline.mic.clipping ? " TOO LOUD" : "", cpuPercent, (unsigned long)lost, (unsigned long)ESP.getFreeHeap());
  }

  delay(2);
}
