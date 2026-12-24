// Sound processing for the stethoscope. No Arduino code in here, so it can be
// tested on a PC (tests/heart_app/test_sound.cpp).
#pragma once
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static const float SOUND_PI = 3.1415926535897932f;
static const int   SOUND_RATE = 4000;                 // samples per second after the first step
static const float VOLTS_PER_COUNT = 0.000729f;       // ESP32-C3 ADC at 12 dB attenuation

// Q values for a 4th-order Butterworth made of two biquads
static const float BUTTER_Q1 = 0.5412f;
static const float BUTTER_Q2 = 1.3066f;

// ---------------- FILTERS ----------------
struct Biquad {
  float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
  float z1 = 0, z2 = 0;

  void setLowPass(float fc, float fs, float Q)  { set(fc, fs, Q, 0); }
  void setHighPass(float fc, float fs, float Q) { set(fc, fs, Q, 1); }
  void setNotch(float fc, float fs, float Q)    { set(fc, fs, Q, 2); }
  void reset() { z1 = z2 = 0; }

  inline float process(float x) {
    float y = b0 * x + z1;
    z1 = b1 * x - a1 * y + z2;
    z2 = b2 * x - a2 * y;
    return y;
  }

private:
  void set(float fc, float fs, float Q, int type) {
    float w = 2.0f * SOUND_PI * fc / fs, c = cosf(w), al = sinf(w) / (2.0f * Q), a0 = 1.0f + al;
    if(type == 0)      { b1 = (1.0f - c) / a0;   b0 = b2 = b1 / 2.0f; }
    else if(type == 1) { b1 = -(1.0f + c) / a0;  b0 = b2 = -b1 / 2.0f; }
    else               { b0 = b2 = 1.0f / a0;    b1 = -2.0f * c / a0; }
    a1 = -2.0f * c / a0;
    a2 = (1.0f - al) / a0;
    reset();
  }
};

// Takes the ADC's 32,000 readings a second down to 4,000. The filter removes
// everything that would fold back into the sounds we want. Whole numbers only,
// because this chip has no hardware for decimals.
struct Decimator {
  static const int TAPS = 96, STEP = 8;
  int16_t h[TAPS], buf[TAPS];
  int     fill = 0;
  float   scale = 0;

  void begin() {
    int32_t sum = 0;
    for(int k = 0; k < TAPS; k++) {
      float t = k - (TAPS - 1) / 2.0f, fc = 2000.0f / 32000.0f;
      float w = 0.54f - 0.46f * cosf(2.0f * SOUND_PI * k / (TAPS - 1));
      h[k] = (int16_t)lrintf(131072.0f * w * sinf(2.0f * SOUND_PI * fc * t) / (SOUND_PI * t));
      sum += h[k];
    }
    scale = VOLTS_PER_COUNT / sum;
    fill = 0;
  }

  // Returns how many samples (in volts) were written to out
  int run(const uint16_t* in, int n, float* out) {
    int m = 0;
    for(int i = 0; i < n; i++) {
      buf[fill++] = (int16_t)in[i];
      if(fill < TAPS) continue;
      int32_t a = 0;
      for(int k = 0; k < TAPS; k++) a += (int32_t)buf[k] * h[k];
      out[m++] = a * scale;
      memmove(buf, buf + STEP, (TAPS - STEP) * sizeof(int16_t));
      fill = TAPS - STEP;
    }
    return m;
  }
};

// Mains hum and its overtones
static const float HUM_HZ[4] = {50, 100, 150, 200};
static const float HUM_Q[4]  = {12, 16, 20, 22};

enum ListenMode { LISTEN_HEART, LISTEN_LUNG, LISTEN_WIDE };

// What you see on the trace and hear in a recording
struct ListenFilter {
  Biquad f[8];
  int    n = 0;

  // top is the highest frequency kept in heart mode: 100, 200 or 400 Hz
  void configure(int mode, int top, bool hum) {
    float lo = 25, hi = top;
    if(mode == LISTEN_LUNG) { lo = 100; hi = 1000; }
    if(mode == LISTEN_WIDE) { lo = 20;  hi = 1500; }
    f[0].setHighPass(lo, SOUND_RATE, BUTTER_Q1);  f[1].setHighPass(lo, SOUND_RATE, BUTTER_Q2);
    f[2].setLowPass(hi, SOUND_RATE, BUTTER_Q1);   f[3].setLowPass(hi, SOUND_RATE, BUTTER_Q2);
    n = 4;
    for(int k = 0; hum && k < 4; k++)
      if(HUM_HZ[k] > lo * 0.7f && HUM_HZ[k] < hi * 1.3f) f[n++].setNotch(HUM_HZ[k], SOUND_RATE, HUM_Q[k]);
  }

  inline float process(float x) {
    for(int i = 0; i < n; i++) x = f[i].process(x);
    return x;
  }
};

// What the beat finder hears: always 25-150 Hz, whatever you are listening to
struct BeatFilter {
  Biquad lp1, lp2, hp1, hp2, notch[3];
  bool   hum = true;
  int    skip = 0;

  BeatFilter() {
    lp1.setLowPass(150, SOUND_RATE, BUTTER_Q1);  lp2.setLowPass(150, SOUND_RATE, BUTTER_Q2);
    hp1.setHighPass(25, 1000, BUTTER_Q1);        hp2.setHighPass(25, 1000, BUTTER_Q2);
    configure(true);
  }
  void configure(bool humFilter) {
    hum = humFilter;
    for(int k = 0; k < 3; k++) notch[k].setNotch(HUM_HZ[k], 1000, HUM_Q[k]);
  }

  // True on every 4th sample, when out holds a new value (1000 a second)
  inline bool process(float x, float& out) {
    x = lp2.process(lp1.process(x));
    if(++skip < 4) return false;
    skip = 0;
    x = hp2.process(hp1.process(x));
    if(hum) for(int k = 0; k < 3; k++) x = notch[k].process(x);
    out = x;
    return true;
  }
};

// Turns the sound down between beats. It learns the background from the
// quietest moments of the last few seconds. Works in blocks of 64 samples and
// runs one block (16 ms) behind, so it opens just before a beat, not after.
struct NoiseReducer {
  static const int BLOCK = 64;
  float held[BLOCK] = {0};
  float env = 0, slow = 0, gain = 1;
  float lowest = 1e9f, past[3] = {1e9f, 1e9f, 1e9f};
  int   blocks = 0;

  void process(float* y, int level) {
    float m = 0;
    for(int i = 0; i < BLOCK; i++) m += fabsf(y[i]);
    m /= BLOCK;

    env = m > env * 0.7f ? m : env * 0.7f;
    slow += (m - slow) * 0.3f;
    if(slow < lowest) lowest = slow;
    if(++blocks >= SOUND_RATE / BLOCK) {          // once a second
      past[2] = past[1]; past[1] = past[0]; past[0] = lowest;
      lowest = slow; blocks = 0;
    }

    float target = 1;
    if(level > 0) {
      static const float STRENGTH[4] = {0, 1.5f, 6, 18}, LEAST[4] = {1, 0.5f, 0.2f, 0.08f};
      float floorLevel = lowest;
      for(int k = 0; k < 3; k++) if(past[k] < floorLevel) floorLevel = past[k];
      floorLevel *= 1.7f;
      if(floorLevel > 1e-7f) {
        float r = env / floorLevel, s = r * r - 1;
        if(s < 0) s = 0;
        target = s / (s + STRENGTH[level]);
      }
      if(target < LEAST[level]) target = LEAST[level];
    }

    float step = (target - gain) / BLOCK;
    for(int i = 0; i < BLOCK; i++) {
      float x = y[i];
      gain += step;
      y[i] = held[i] * gain;
      held[i] = x;
    }
    gain = target;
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
  static const int WINDOWS = 8;
  float peaks[WINDOWS];
  int   count, head, samples;
  float cur, gainDb;

  AutoGain() { reset(); }
  void reset() { count = head = samples = 0; cur = 0; gainDb = 24; }

  float update(const float* x, int n) {
    for(int i = 0; i < n; i++) { float a = fabsf(x[i]); if(a > cur) cur = a; }
    samples += n;
    if(samples >= SOUND_RATE) {
      peaks[head] = cur;
      head = (head + 1) % WINDOWS;
      if(count < WINDOWS) count++;
      samples = 0; cur = 0;
    }
    float v[WINDOWS];
    for(int i = 0; i < count; i++) v[i] = peaks[i];
    float ref = medianOf(v, count);
    if(ref > 1e-6f) {                               // silence: leave gain alone
      float want = 20.0f * log10f(0.6f / ref);
      if(want < 0)  want = 0;
      if(want > 60) want = 60;
      float step = 6.0f * n / SOUND_RATE;           // at most 6 dB per second
      if(want > gainDb + step)      gainDb += step;
      else if(want < gainDb - step) gainDb -= step;
      else                          gainDb = want;
    }
    return powf(10.0f, gainDb / 20.0f);
  }
};

// Is the microphone there, and is it too loud or too quiet? The MAX9814 rests
// at 1.25 V. The pin has a weak pull-down, so an unplugged mic reads 0 V.
struct MicCheck {
  bool  present = true, clipping = false, faint = false;
  float rest = -1;                                  // resting voltage
  float sum = 0, sq = 0;
  int   blocks = 0, hold = 0;

  void push(const float* v, int n) {                // volts, straight from the ADC
    if(rest < 0) rest = v[0];
    float peak = 0;
    for(int i = 0; i < n; i++) {
      float d = v[i] - rest, a = fabsf(d);
      sum += d; sq += d * d;
      if(a > peak) peak = a;
    }
    if(peak > 0.95f) hold = 2 * SOUND_RATE / n;     // the mic's output ends near +/- 1 V
    else if(hold > 0) hold--;
    clipping = hold > 0;
    if(++blocks * n >= SOUND_RATE / 2) {
      float k = 1.0f / (blocks * n), m = sum * k;
      faint = sq * k - m * m < 0.004f * 0.004f;
      rest += m;
      present = rest > 0.6f && rest < 1.9f;
      sum = sq = 0; blocks = 0;
    }
  }
};

// ---------------- RECORDING ----------------
// Stores the sound before gain. Each block of 64 samples has its own scale, so
// faint sounds keep their detail in 16 bits and loud ones do not clip.
struct Recorder {
  static const int BLOCK = 64;
  int16_t* data = nullptr;
  uint8_t* shifts = nullptr;               // one per block: capacity / 64 + 1
  size_t   capacity = 0, stored = 0;
  float    pending[BLOCK];
  int      nPending = 0;
  float    loudest = 0;

  void begin(int16_t* d, uint8_t* s, size_t cap) {
    data = d; shifts = s; capacity = cap;
    stored = 0; nPending = 0; loudest = 0;
  }
  bool push(float x) {                     // false when full
    if(stored + nPending >= capacity) return false;
    pending[nPending++] = x;
    if(nPending == BLOCK) flush();
    return true;
  }
  void finish() { flush(); }

  size_t size() const { return stored; }
  float at(size_t i) const { return data[i] / (32767.0f * (float)(1u << shifts[i / BLOCK])); }
  float top() const { return loudest > 1e-6f ? loudest : 1e-6f; }     // loudest moment, in volts

private:
  void flush() {
    if(nPending == 0) return;
    float pk = 0;
    for(int i = 0; i < nPending; i++) { float a = fabsf(pending[i]); if(a > pk) pk = a; }
    if(pk > loudest) loudest = pk;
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
