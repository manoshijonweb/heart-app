// Finds the heartbeat: how fast it is, and where each lub (S1) and dub (S2) is.
// No Arduino code in here, so it can be tested on a PC
// (tests/heart_app/test_heart.cpp).
#pragma once
#include <math.h>
#include <stdint.h>
#include <algorithm>

enum SoundKind { SOUND_LUB = 1, SOUND_DUB = 2, SOUND_BEAT = 3 };  // BEAT: only one sound per beat, so it could be either
enum Verdict   { NO_BEAT, STEADY_BEAT, LUB_DUB };

struct HeartSound {
  uint32_t start, at, end;               // in points of 10 ms since the board started
  uint8_t  kind, level;                  // level 100 = a typical beat
};

struct HeartFinder {
  static const int RATE = 100;           // loudness values per second
  static const int RING = 1024;          // must be a power of two, and longer than LOOK
  static const int LOOK = 800;           // looks at the last 8 seconds
  static const int HALF = LOOK / 2;      // most of the work is done at 50 values per second
  static const int LAG_MIN = 16, LAG_MAX = 75;      // about 180 to 40 BPM, in steps of 20 ms
  static const int LAG_FAST = 8;         // beats this fast are detected, not shown
  static const int TREND = 37;           // half of a 1.5 s window
  static const int MID = 3;              // half the width of the smoothing
  static const int MAX_SOUNDS = 56;
  static constexpr float MIN_QUALITY = 0.35f;

  float ring[RING];
  volatile uint32_t total = 0;           // written by the capture task only

  // Results of the last look
  int        bpm = 0, count = 0;
  float      quality = 0;                // 0 to 1: how well the rhythm repeats
  float      contrast = 0;               // beats compared with the background
  float      period = 0, gap = 0;        // beat to beat, and lub to dub, in points
  Verdict    verdict = NO_BEAT;
  uint32_t   from = 0;                   // the look covers everything since this point
  HeartSound sounds[MAX_SOUNDS];

  void reset() { total = 0; clear(); }
  bool ready() const { return total >= 5 * RATE; }        // enough sound yet?

  // Average loudness of the last 10 ms in the 25-150 Hz band
  inline void push(float loudness) {
    ring[total & (RING - 1)] = loudness;
    total = total + 1;
  }

  // The capture task may keep pushing meanwhile: the ring is 2 s longer than the look
  void analyze() {
    clear();
    uint32_t end = total & ~1u;
    int n = (int)(end < (uint32_t)LOOK ? end : (uint32_t)LOOK) / 2;
    from = end - 2 * n;
    if(!ready()) return;

    static float e[HALF], s[HALF], o[HALF], c[HALF];
    static uint8_t back[HALF];

    for(int i = 0; i < n; i++) e[i] = 0.5f * (raw(from + 2 * i) + raw(from + 2 * i + 1));

    // Limit knocks to 1.5x the typical beat
    float lim = 1.5f * typicalPeak(e, n);
    if(lim < 1e-7f) return;                               // silence
    for(int i = 0; i < n; i++) if(e[i] > lim) e[i] = lim;

    // Smoothing (1 2 3 4 3 2 1), because real beats are not perfectly regular.
    // It also flattens ripples of about 10 a second, which come from WiFi and
    // from fans humming at two close pitches. s[i] is centred on e[i + MID].
    int m = n - 2 * MID;
    float mean = 0;
    for(int i = 0; i < m; i++) {
      s[i] = (e[i] + e[i + 6] + 2 * (e[i + 1] + e[i + 5]) + 3 * (e[i + 2] + e[i + 4]) + 4 * e[i + 3]) / 16.0f;
      mean += s[i];
    }
    mean /= m;

    std::copy(s, s + m, o);
    std::nth_element(o, o + m * 3 / 10, o + m);
    float quiet = o[m * 3 / 10], peak = typicalPeak(s, m);
    contrast = quiet > 1e-9f ? peak / quiet : 99;
    if(contrast > 99) contrast = 99;

    float lag = rhythm(s, e, m, mean);
    if(lag <= 0) return;

    // Heart sounds are short bursts with quiet in between. Two fans humming at
    // close pitches can pulse at the same speed, but swell smoothly instead.
    float m2 = 0, m3 = 0;
    for(int i = 0; i < m; i++) { float d = s[i] - mean, d2 = d * d; m2 += d2; m3 += d2 * d; }
    m2 /= m; m3 /= m;
    float burst = m3 / (m2 * sqrtf(m2) + 1e-20f);         // skewness
    if(burst < 0.32f || (quality < 0.5f && burst < 0.8f)) return;

    // Height of each moment above the background: 0 = background, 1 = typical beat
    for(int i = 0; i < m; i++) {
      o[i] = (s[i] - quiet) / (peak - quiet + 1e-9f);
      if(o[i] < 0) o[i] = 0;
    }

    // Best chain of moments about one beat apart
    int a = (int)(0.78f * lag), b = (int)(1.25f * lag + 1), beats[32], nb = 0;
    float cost[48];
    for(int j = a; j <= b; j++) { float d = (j - lag) / lag; cost[j - a] = 20.0f * d * d; }
    for(int i = 0; i < m; i++) {
      float best = 0; int bj = 0;
      for(int j = a; j <= b && j <= i; j++) { float v = c[i - j] - cost[j - a]; if(v > best) { best = v; bj = j; } }
      c[i] = o[i] + best;
      back[i] = (uint8_t)bj;
    }
    int last = m - 1;
    for(int i = m - b; i < m; i++) if(c[i] > c[last]) last = i;
    for(int i = last; nb < 32; i -= back[i]) { beats[nb++] = i; if(!back[i]) break; }
    std::reverse(beats, beats + nb);

    int heard = 0;
    for(int k = 0; k < nb; k++) if(o[beats[k]] > 0.2f) heard++;
    if(heard < 4 || heard < 0.6f * nb) return;

    bpm = (int)(60.0f * RATE / 2 / lag + 0.5f);
    period = 2 * lag;
    verdict = STEADY_BEAT;

    int second = secondSound(o, m, beats, nb, lag);       // steps after the beat, 0 if none
    mark(beats, nb, lag, second, quiet, peak);
  }

private:
  float raw(uint32_t p) const { return ring[p & (RING - 1)]; }
  float smooth(uint32_t p) const { return 0.25f * (raw(p - 1) + 2 * raw(p) + raw(p + 1)); }

  void clear() { bpm = 0; count = 0; quality = contrast = period = gap = 0; verdict = NO_BEAT; }

  // Median of the loudest moment in each second
  static float typicalPeak(const float* v, int n) {
    float pk[LOOK / RATE]; int np = 0;
    for(int i = 0; i + RATE / 2 <= n; i += RATE / 2) pk[np++] = *std::max_element(v + i, v + i + RATE / 2);
    std::sort(pk, pk + np);
    return np ? pk[np / 2] : 0;
  }

  // Time between beats in steps of 20 ms, or 0. Compares the loudness with
  // itself, shifted by every possible beat length. e is used as scratch.
  float rhythm(const float* s, float* e, int m, float mean) {
    // Remove slow changes in loudness (breathing, moving the mic), which would
    // otherwise look like a pattern
    float r0 = 0, sum = 0;
    int lo = 0, hi = 0;                                   // sum covers s[lo] .. s[hi - 1]
    for(int i = 0; i < m; i++) {
      while(hi < m && hi <= i + TREND) sum += s[hi++];
      while(lo < i - TREND) sum -= s[lo++];
      e[i] = (s[i] - sum / (hi - lo)) / mean;
      r0 += e[i] * e[i];
    }
    if(r0 / m < 0.01f) return 0;                          // steady hum

    float r[LAG_MAX + 2];
    for(int lag = LAG_FAST - 1; lag <= LAG_MAX + 1; lag++) {
      float a = 0;
      for(int i = 0; i + lag < m; i++) a += e[i] * e[i + lag];
      r[lag] = a / r0;
    }
    int best = 0;
    for(int lag = LAG_MIN; lag <= LAG_MAX; lag++)
      if(r[lag] >= r[lag - 1] && r[lag] > r[lag + 1] && (!best || r[lag] > r[best])) best = lag;
    if(!best || r[best] <= 0) return 0;

    // Faster than about 185 BPM: say nothing instead of showing half the rate
    for(int lag = LAG_FAST; lag < LAG_MIN; lag++)
      if(r[lag] >= r[lag - 1] && r[lag] > r[lag + 1] && r[lag] > 0.85f * r[best]) return 0;

    quality = r[best] > 1 ? 1 : r[best];
    if(quality < MIN_QUALITY) return 0;
    float d = r[best - 1] - 2 * r[best] + r[best + 1];
    return best + (d < 0 ? 0.5f * (r[best - 1] - r[best + 1]) / d : 0);
  }

  // Lays all beats on top of each other and looks for a second sound in between
  int secondSound(const float* o, int m, const int* beats, int nb, float lag) const {
    float fold[LAG_MAX + 2];
    int L = (int)(lag + 0.5f);
    for(int d = 0; d <= L; d++) {
      float t = 0; int k = 0;
      for(int b = 0; b < nb; b++) if(beats[b] + d < m) { t += std::min(o[beats[b] + d], 1.5f); k++; }
      fold[d] = k ? t / k : 0;
    }
    int best = 0; float rise = 0;
    for(int d = 6; d <= L - 6; d++) {
      if(fold[d] < fold[d - 1] || fold[d] <= fold[d + 1]) continue;
      float before = *std::min_element(fold, fold + d), after = *std::min_element(fold + d, fold + L + 1);
      float up = fold[d] - std::max(before, after);
      if(up > rise) { rise = up; best = d; }
    }
    if(rise < 0.12f * fold[0]) return 0;

    // Lub to dub takes 0.16 to 0.46 s. Anything else is not a heart's two sounds.
    int apart = std::min(best, L - best);
    if(apart < 8 || apart > 23) return 0;

    // It must be there in most beats, not just loud in one or two
    int there = 0, seen = 0;
    for(int b = 0; b < nb; b++) {
      int p = beats[b] + best;
      if(p + 2 >= m) continue;
      seen++;
      if(*std::max_element(o + p - 2, o + p + 3) > fold[best] - 0.7f * rise) there++;
    }
    return there >= 0.7f * seen ? best : 0;
  }

  // Loudest point near p, and how far the sound reaches on both sides
  bool measure(int32_t p, int reach, float quiet, float peak, float least, uint8_t kind) {
    int32_t lo = std::max<int32_t>(p - reach, from + 1), hi = std::min<int32_t>(p + reach, from + 2 * HALF - 2);
    hi = std::min<int32_t>(hi, (int32_t)total - 2);
    if(count > 0) lo = std::max<int32_t>(lo, sounds[count - 1].end + 1);
    if(lo > hi || count >= MAX_SOUNDS) return false;
    int32_t at = lo; float v = 0;
    for(int32_t i = lo; i <= hi; i++) { float x = smooth(i); if(x > v) { v = x; at = i; } }
    float up = v - quiet;
    if(up < least * (peak - quiet)) return false;
    float edge = quiet + 0.25f * up;
    int32_t a = std::max<int32_t>(at - 2, from + 1), b = std::min<int32_t>(at + 3, (int32_t)total - 1);
    while(at - a < 12 && a > (int32_t)from + 1 && smooth(a - 1) > edge) a--;
    while(b - at < 13 && b < (int32_t)total - 2 && smooth(b + 1) > edge) b++;
    if(count > 0 && a <= (int32_t)sounds[count - 1].end) a = sounds[count - 1].end + 1;
    if(a > at) return false;
    float level = 100.0f * up / (peak - quiet + 1e-9f);
    sounds[count++] = {(uint32_t)a, (uint32_t)at, (uint32_t)b, kind, (uint8_t)std::min(level, 250.0f)};
    return true;
  }

  void mark(const int* beats, int nb, float lag, int second, float quiet, float peak) {
    int L = (int)(lag + 0.5f);
    // The heart rests longer after the dub than after the lub, so the sound
    // followed by the shorter gap is the lub
    bool beatIsLub = second <= L - second;
    int apart = 2 * (beatIsLub ? second : L - second);
    int lubs = 0, dubs = 0; float gaps = 0;
    for(int k = 0; k < nb; k++) {
      int32_t p = from + 2 * (beats[k] + MID);
      if(!second) { measure(p, 7, quiet, peak, 0.2f, SOUND_BEAT); continue; }
      int32_t lub = beatIsLub ? p : p - apart, dub = lub + apart;
      int before = count;
      bool l = measure(lub, 7, quiet, peak, 0.12f, SOUND_LUB);
      if(l) { lubs++; dub = beatIsLub ? (int32_t)sounds[before].at + apart : dub; }
      if(measure(dub, 7, quiet, peak, 0.08f, SOUND_DUB)) {
        dubs++;
        if(l) gaps += sounds[count - 1].at - sounds[before].at;
      }
    }
    if(second && lubs >= 3 && dubs >= 3) { verdict = LUB_DUB; gap = gaps / std::min(lubs, dubs); }
    else for(int i = 0; i < count; i++) sounds[i].kind = SOUND_BEAT;
  }
};

// Stops the display flickering, and makes a lucky match in noise unlikely. With
// two looks a second: a clear beat is shown once three looks in a row agree, a
// weak one has to last 4 s, and both are dropped after 2 s without agreement.
struct BeatLock {
  int     bpm = 0;
  Verdict verdict = NO_BEAT;
  int     last[3] = {0, 0, 0}, fails = 0, agreed = 0;
  Verdict seen[3] = {NO_BEAT, NO_BEAT, NO_BEAT};

  void update(int newBpm, Verdict v, float quality) {
    last[2] = last[1]; last[1] = last[0]; last[0] = newBpm;
    seen[2] = seen[1]; seen[1] = seen[0]; seen[0] = v;
    int lo = std::min(last[0], std::min(last[1], last[2])), hi = std::max(last[0], std::max(last[1], last[2]));
    if(lo > 0 && hi - lo <= 0.12f * hi) {
      fails = 0;
      agreed++;
      if(bpm == 0 && quality < 0.5f && agreed < 6) return;
      bpm = last[0] + last[1] + last[2] - lo - hi;        // the middle one
      int pairs = (seen[0] == LUB_DUB) + (seen[1] == LUB_DUB) + (seen[2] == LUB_DUB);
      verdict = pairs >= 2 ? LUB_DUB : STEADY_BEAT;
    } else {
      agreed = 0;
      if(++fails >= 4) { bpm = 0; verdict = NO_BEAT; }
    }
  }
};

// Collects the sounds of a whole recording. Each look replaces what the
// previous looks said about the same stretch.
struct SoundLog {
  static const int MAX = 160;
  static const uint32_t EDGE = 30;       // the first 0.3 s of a look is less certain
  HeartSound s[MAX];
  int n = 0;

  void clear() { n = 0; }
  void merge(const HeartSound* fresh, int count, uint32_t from) {
    uint32_t cut = from + EDGE;
    while(n > 0 && s[n - 1].at >= cut) n--;
    for(int i = 0; i < count && n < MAX; i++) if(fresh[i].at >= cut) s[n++] = fresh[i];
  }
};
