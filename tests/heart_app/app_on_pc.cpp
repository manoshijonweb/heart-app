// Runs the real C3_heart_app.ino on a PC. A made-up heart takes the place of the
// microphone. Requests arrive on stdin just as they do over USB ("GET /live").
// "SIM bpm mV noise plugged" changes the heart: SIM 72 300 40 1
// "DIP ms" makes free memory low for that long: DIP 400
//
// The heart starts with the first reading: lub number k is loudest at
// k * 60 / bpm + 0.022 s. Its dub follows after 0.446 - 0.0021 * bpm s, because
// the two sounds get closer when the heart speeds up.
#include "arduino_stub.h"
#include "../../C3_heart_app/C3_heart_app.ino"
#include <iostream>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

struct NoMoreSound {};
static uint64_t made = 0, wantedReadings = 0;              // at 32,000 a second
static volatile double simBpm = 72, simMv = 300, simNoise = 40;
static volatile int plugged = 1;
static volatile bool quit = false;

static double burst(double t, double tau, double f1, double f2) {       // loudest at t = tau
  if(t < 0 || t > 7 * tau) return 0;
  return t / tau * exp(1 - t / tau) * 0.5 * (sin(6.283185 * f1 * t) + sin(6.283185 * f2 * t));
}

static uint16_t reading(uint64_t i) {
  if(!plugged) return 0;
  static uint32_t r = 1;
  r ^= r << 13; r ^= r >> 17; r ^= r << 5;
  double t = i / 32000.0, v = simNoise * 1.7 * (r / 2147483648.0 - 1) + 16 * sin(6.283185 * 100 * t);       // noise and mains hum, in mV
  if(simBpm > 0) {
    double b = fmod(t, 60 / simBpm), gap = 0.446 - 0.0021 * simBpm;
    v += simMv * (burst(b, 0.022, 38, 62) + 0.7 * burst(b - gap - 0.008, 0.014, 55, 85));
  }
  double counts = (1250 + v) / 0.729;
  return (uint16_t)constrain(counts, 0.0, 4095.0);
}

esp_err_t adc_continuous_read(adc_continuous_handle_t, uint8_t* out, uint32_t size, uint32_t* got, uint32_t) {
  uint64_t left = wantedReadings - made;
  if(left < 256) throw NoMoreSound();                      // the way out of the capture task's endless loop
  uint32_t n = (uint32_t)min<uint64_t>(left, size / SOC_ADC_DIGI_RESULT_BYTES);
  for(uint32_t i = 0; i < n; i++) { adc_digi_output_data_t d = {}; d.type2.data = reading(made++); memcpy(out + 4 * i, &d, 4); }
  *got = 4 * n;
  return ESP_OK;
}

int main() {
#ifdef _WIN32
  _setmode(_fileno(stdout), _O_BINARY);
#endif
  std::thread([] {
    std::string l;
    while(std::getline(std::cin, l)) {
      double b, m, n; int p;
      if(sscanf(l.c_str(), "SIM %lf %lf %lf %d", &b, &m, &n, &p) == 4) { simBpm = b; simMv = m; simNoise = n; plugged = p; continue; }
      if(sscanf(l.c_str(), "DIP %d", &p) == 1) { dipUntil = esp_timer_get_time() + p * 1000; continue; }
      std::lock_guard<std::mutex> g(Serial.lock);
      for(char c : l) Serial.in.push_back(c);
      Serial.in.push_back('\n');
    }
    quit = true;
  }).detach();

  setup();
  int64_t start = esp_timer_get_time();
  while(!quit) {
    wantedReadings = (uint64_t)((esp_timer_get_time() - start) * 0.032);
    try { captureTask(nullptr); } catch(NoMoreSound&) {}
    loop();
  }
  return 0;
}
