// Signal processing for the stethoscope. No Arduino code in here, so it can
// be tested on a PC (see tests/test_dsp.cpp).
#pragma once
#include <math.h>
#include <stddef.h>
#include <stdint.h>

static const float DSP_PI = 3.1415926535897932f;

// Q values for a 4th-order Butterworth made of two biquads
static const float BUTTER_Q1 = 0.5412f;
static const float BUTTER_Q2 = 1.3066f;

// ---------------- FILTERS ----------------
struct Biquad {
  float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
  float z1 = 0, z2 = 0;

  void setLowPass(float fc, float fs, float Q) {
    float w = 2.0f * DSP_PI * fc / fs, c = cosf(w), al = sinf(w) / (2.0f * Q);
    float a0 = 1.0f + al;
    b0 = (1.0f - c) / 2.0f / a0;  b1 = (1.0f - c) / a0;  b2 = b0;
    a1 = -2.0f * c / a0;          a2 = (1.0f - al) / a0;
  }

  void setHighPass(float fc, float fs, float Q) {
    float w = 2.0f * DSP_PI * fc / fs, c = cosf(w), al = sinf(w) / (2.0f * Q);
    float a0 = 1.0f + al;
    b0 = (1.0f + c) / 2.0f / a0;  b1 = -(1.0f + c) / a0;  b2 = b0;
    a1 = -2.0f * c / a0;          a2 = (1.0f - al) / a0;
  }

  // Boosts everything well below fc by gainDb, and by half of that at fc
  void setLowShelf(float fc, float fs, float gainDb) {
    float A = powf(10.0f, gainDb / 40.0f);
    float w = 2.0f * DSP_PI * fc / fs, c = cosf(w);
    float k = 2.0f * sqrtf(A) * sinf(w) * 0.70710678f;
    float a0 = (A + 1) + (A - 1) * c + k;
    b0 = A * ((A + 1) - (A - 1) * c + k) / a0;
    b1 = 2 * A * ((A - 1) - (A + 1) * c) / a0;
    b2 = A * ((A + 1) - (A - 1) * c - k) / a0;
    a1 = -2 * ((A - 1) + (A + 1) * c) / a0;
    a2 = ((A + 1) + (A - 1) * c - k) / a0;
  }

  void reset() { z1 = z2 = 0; }

  inline float process(float x) {
    float y = b0 * x + z1;
    z1 = b1 * x - a1 * y + z2;
    z2 = b2 * x - a2 * y;
    return y;
  }
};

enum FilterMode { MODE_HEART, MODE_LUNG, MODE_WIDE };

struct BandFilter {
  Biquad hp1, hp2, lp1, lp2, shelf;
  bool useShelf = false;

  void configure(FilterMode m, float fs) {
    float lo = 25, hi = 150;                        // heart: S1 and S2
    if(m == MODE_LUNG) { lo = 100; hi = 1000; }
    if(m == MODE_WIDE) { lo = 20;  hi = 1500; }
    hp1.setHighPass(lo, fs, BUTTER_Q1);  hp2.setHighPass(lo, fs, BUTTER_Q2);
    lp1.setLowPass(hi, fs, BUTTER_Q1);   lp2.setLowPass(hi, fs, BUTTER_Q2);
    shelf.setLowShelf(60, fs, 6);        // makes up for the mic's weak low end
    useShelf = (m == MODE_HEART);
    hp1.reset(); hp2.reset(); lp1.reset(); lp2.reset(); shelf.reset();
  }

  inline float process(float x) {
    float y = lp2.process(lp1.process(hp2.process(hp1.process(x))));
    return useShelf ? shelf.process(y) : y;
  }
};

// ---------------- LEVELS ----------------

// Median of n values (n is small). Sorts v in place.
inline float medianOf(float* v, int n) {
  for(int i = 1; i < n; i++) {
    float t = v[i]; int j = i - 1;
    while(j >= 0 && v[j] > t) { v[j + 1] = v[j]; j--; }
    v[j + 1] = t;
  }
  return n > 0 ? v[n / 2] : 0;
}

// Linear up to 0.8, then bends smoothly so the output never passes 1
inline float softLimit(float x) {
  float a = fabsf(x);
  if(a <= 0.8f) return x;
  float e = (a - 0.8f) * 5.0f;
  float y = 0.8f + 0.2f * e / (1.0f + e);
  return x < 0 ? -y : y;
}

// Follows the typical beat: the median of the loudest moment in each of the
// last 8 seconds. One knock changes one or two of the 8 values, not the median.
struct AutoGain {
  static const int RATE = 4000, WINDOWS = 8;
  float peaks[WINDOWS];
  int   count, head, samples;
  float cur, gainDb;

  AutoGain() { reset(); }
  void reset() { count = head = samples = 0; cur = 0; gainDb = 30; }

  float update(const float* x, int n) {
    for(int i = 0; i < n; i++) { float a = fabsf(x[i]); if(a > cur) cur = a; }
    samples += n;
    if(samples >= RATE) {
      peaks[head] = cur;
      head = (head + 1) % WINDOWS;
      if(count < WINDOWS) count++;
      samples = 0; cur = 0;
    }
    float v[WINDOWS];
    for(int i = 0; i < count; i++) v[i] = peaks[i];
    float ref = medianOf(v, count);
    if(ref > 1e-6f) {                               // silence: leave gain alone
      float want = 20.0f * log10f(0.5f / ref);
      if(want < 0)  want = 0;
      if(want > 60) want = 60;
      float step = 6.0f * n / RATE;                 // at most 6 dB per second
      if(want > gainDb + step)      gainDb += step;
      else if(want < gainDb - step) gainDb -= step;
      else                          gainDb = want;
    }
    return powf(10.0f, gainDb / 20.0f);
  }
};

// Is a microphone connected? A real one gives a different value almost every
// sample; an unconnected pin stays stuck, apart from the odd glitch.
struct MicCheck {
  bool    present = true;                  // until the first second is measured
  int     n = 0, changes = 0;
  int32_t last = 0;

  void push(const int32_t* s, int count) { // raw samples at 16 kHz
    for(int i = 0; i < count; i++) { if(s[i] != last) changes++; last = s[i]; }
    n += count;
    if(n >= 16000) { present = changes > n / 10; n = 0; changes = 0; }
  }
};

// ---------------- RECORDING ----------------
// Stores audio before gain. Each block of 64 samples has its own scale, so
// faint sounds keep their detail in 16 bits and loud ones do not clip.
struct Recorder {
  static const int BLOCK = 64, RATE = 4000, MAX_WINDOWS = 32;
  int16_t* data = nullptr;
  uint8_t* shifts = nullptr;               // one per block: capacity / 64 + 1
  size_t   capacity = 0, stored = 0;
  float    pending[BLOCK];
  int      nPending = 0;
  float    peaks[MAX_WINDOWS];
  int      nPeaks = 0, winSamples = 0;
  float    winPeak = 0, gain = 1;

  bool begin(int16_t* d, uint8_t* s, size_t cap) {
    data = d; shifts = s; capacity = cap;
    stored = 0; nPending = 0; nPeaks = 0; winSamples = 0; winPeak = 0; gain = 1;
    return d && s && cap > 0;
  }

  bool push(float x) {                     // false when full
    if(stored + nPending >= capacity) return false;
    pending[nPending++] = x;
    float a = fabsf(x);
    if(a > winPeak) winPeak = a;
    if(++winSamples >= RATE) closeWindow();
    if(nPending == BLOCK) flush();
    return true;
  }

  void finish() {
    flush();
    if(nPeaks == 0 || winSamples >= RATE / 2) closeWindow();
    float ref = medianOf(peaks, nPeaks);   // typical beat, not the loudest knock
    gain = ref > 1e-6f ? 0.6f / ref : 1;
    if(gain < 1)    gain = 1;
    if(gain > 1000) gain = 1000;
  }

  size_t size() const { return stored; }
  float at(size_t i) const { return data[i] / (32767.0f * (float)(1u << shifts[i / BLOCK])); }
  float playbackGain() const { return gain; }

private:
  void closeWindow() {
    if(nPeaks < MAX_WINDOWS) peaks[nPeaks++] = winPeak;
    winPeak = 0; winSamples = 0;
  }
  void flush() {
    if(nPending == 0) return;
    float pk = 0;
    for(int i = 0; i < nPending; i++) { float a = fabsf(pending[i]); if(a > pk) pk = a; }
    int s = 0;
    while(s < 15 && pk * 2.0f <= 1.0f) { pk *= 2.0f; s++; }
    shifts[stored / BLOCK] = (uint8_t)s;
    float k = 32767.0f * (float)(1u << s);
    for(int i = 0; i < nPending; i++) {
      float v = pending[i] * k;
      if(v >  32767.0f) v =  32767.0f;
      if(v < -32767.0f) v = -32767.0f;
      data[stored++] = (int16_t)lrintf(v);
    }
    nPending = 0;
  }
};

// Phone speakers cannot play 25-150 Hz. This moves the sound up around
// 400 Hz, where they can. Runs at 16 kHz: one 400 Hz cycle is 40 samples.
struct SpeakerShift {
  float table[40];
  int   i = 0;
  SpeakerShift() { for(int k = 0; k < 40; k++) table[k] = sinf(2.0f * DSP_PI * k / 40); }
  inline float process(float x) {
    float y = x * table[i];
    if(++i == 40) i = 0;
    return y;
  }
};
