// Heart rate from the repeating pattern of the heart sounds. No Arduino code
// in here, so it can be tested on a PC (see tests/test_heart_rate.cpp).
#pragma once
#include "dsp.h"

struct HeartRate {
  static const int HOP = 80;               // 4 kHz / 80 = 50 loudness values per s
  static const int ENV_RATE = 50;
  static const int LEN = 8 * ENV_RATE;     // looks at the last 8 seconds
  static const int LAG_MIN = 16, LAG_MAX = 75;     // about 180 to 40 BPM
  static const int LAG_FAST = 8;           // beats this fast are detected, not shown
  static const int TREND = 37;             // half of a 1.5 s window
  static constexpr float MIN_QUALITY = 0.35f;

  float env[LEN];
  int   head = 0, count = 0, n = 0;
  float acc = 0;
  int   bpm = 0;
  float quality = 0;

  void reset() { head = count = n = 0; acc = 0; bpm = 0; quality = 0; }

  inline void push(float x) {              // heart-band sample at 4 kHz, before gain
    acc += fabsf(x);
    if(++n == HOP) {
      env[head] = acc / HOP;
      if(++head == LEN) head = 0;
      if(count < LEN) count++;
      acc = 0; n = 0;
    }
  }

  bool ready() const { return count >= 5 * ENV_RATE; }     // enough audio yet?

  bool compute() {
    bpm = 0; quality = 0;
    if(!ready()) return false;

    // Oldest first
    float e[LEN];
    int start = (head - count + LEN) % LEN;
    for(int i = 0; i < count; i++) e[i] = env[(start + i) % LEN];

    // Limit knocks to 1.5x the typical beat
    float pk[LEN / ENV_RATE]; int np = 0;
    for(int i = 0; i + ENV_RATE <= count; i += ENV_RATE) {
      float m = 0;
      for(int k = 0; k < ENV_RATE; k++) if(e[i + k] > m) m = e[i + k];
      pk[np++] = m;
    }
    float lim = 1.5f * medianOf(pk, np);
    if(lim < 1e-7f) return false;          // silence
    for(int i = 0; i < count; i++) if(e[i] > lim) e[i] = lim;

    // Light smoothing (1 2 3 2 1): real beats are not perfectly regular
    float s[LEN]; int m = count - 4;
    float mean = 0;
    for(int i = 0; i < m; i++) {
      s[i] = (e[i] + 2 * e[i + 1] + 3 * e[i + 2] + 2 * e[i + 3] + e[i + 4]) / 9.0f;
      mean += s[i];
    }
    mean /= m;

    // Remove slow changes in loudness (breathing, moving the mic), which would
    // otherwise look like a pattern. e[] is reused for the result.
    float r0 = 0, sum = 0;
    int lo = 0, hi = 0;                    // sum covers s[lo] .. s[hi - 1]
    for(int i = 0; i < m; i++) {
      while(hi < m && hi <= i + TREND) sum += s[hi++];
      while(lo < i - TREND) sum -= s[lo++];
      e[i] = (s[i] - sum / (hi - lo)) / mean;
      r0 += e[i] * e[i];
    }
    if(r0 / m < 0.01f) return false;       // steady hum: loudness varies under 10%

    // How well does the pattern match itself, shifted by each lag?
    float r[LAG_MAX + 2];
    for(int lag = LAG_FAST - 1; lag <= LAG_MAX + 1; lag++) {
      float a = 0;
      for(int i = 0; i + lag < m; i++) a += e[i] * e[i + lag];
      r[lag] = a / r0;
    }
    int best = 0;
    for(int lag = LAG_MIN; lag <= LAG_MAX; lag++)
      if(r[lag] >= r[lag - 1] && r[lag] > r[lag + 1] && (!best || r[lag] > r[best])) best = lag;
    if(!best || r[best] <= 0) return false;

    // Faster than about 185 BPM: say nothing instead of showing half the rate
    for(int lag = LAG_FAST; lag < LAG_MIN; lag++)
      if(r[lag] >= r[lag - 1] && r[lag] > r[lag + 1] && r[lag] > 0.85f * r[best]) return false;

    quality = r[best] > 1 ? 1 : r[best];
    if(quality < MIN_QUALITY) return false;

    float d = r[best - 1] - 2 * r[best] + r[best + 1];
    float lag = best + (d < 0 ? 0.5f * (r[best - 1] - r[best + 1]) / d : 0);
    bpm = (int)(60.0f * ENV_RATE / lag + 0.5f);
    return true;
  }
};
