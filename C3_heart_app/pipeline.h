// The whole path of the sound, from ADC readings to the trace, the beat finder
// and the recording. No Arduino code in here, so it can be tested on a PC.
#pragma once
#include <atomic>
#include "heart.h"
#include "sound.h"

struct Settings {
  int  mode = LISTEN_HEART;
  int  top = 200;                        // heart mode: 100, 200 or 400 Hz
  int  quiet = 2;                        // noise reduction: 0 off, 1 low, 2 medium, 3 high
  bool hum = true;                       // 50 Hz mains filter
  bool autoGain = true;                  // height of the trace
  int  gainDb = 30;                      // used when autoGain is off, 0 to 60
};

struct Pipeline {
  static const int BLOCK = NoiseReducer::BLOCK;      // 64 samples, 16 ms
  static const int PER_POINT = SOUND_RATE / HeartFinder::RATE;
  static const int RING = HeartFinder::RING;

  Decimator    decimator;
  MicCheck     mic;
  ListenFilter listen;
  BeatFilter   beat;
  NoiseReducer reducer;
  AutoGain     agc;
  HeartFinder  heart;
  Recorder     recorder;

  // The trace: lowest and highest value of every 10 ms, -100 to 100
  int8_t lows[RING], highs[RING];
  volatile uint32_t points = 0;

  std::atomic<bool> recording{false};
  uint32_t recordStart = 0;              // point at which the recording begins

  float gainNow = 1, rms = 0, peak = 0;  // rms and peak are after gain
  float level = 0;                       // before gain, in volts

  void begin() {
    decimator.begin();
    mic = MicCheck(); beat = BeatFilter(); reducer = NoiseReducer(); agc.reset(); heart.reset();
    now = Settings(); listen.configure(now.mode, now.top, now.hum);
    points = 0; filled = 0; inPoint = 0; loud = 0; rest = 0; settled = false; recording = false; meterN = 0; meterSum = meterPeak = 0;
    for(int i = 0; i < BLOCK / 4; i++) heldBeat[i] = 0;
  }

  // Changes only what is different, so moving the gain does not disturb the sound
  void configure(const Settings& s) {
    if(s.mode != now.mode || s.top != now.top || s.hum != now.hum) {
      listen.configure(s.mode, s.top, s.hum);
      if(s.hum != now.hum) beat.configure(s.hum);
      if(s.mode != now.mode) { agc.reset(); reducer = NoiseReducer(); }
    }
    now = s;
  }

  void startRecording(int16_t* data, uint8_t* shifts, size_t capacity) {
    recorder.begin(data, shifts, capacity);
    skip = SOUND_RATE / 2;               // pressing the button shakes the mic
    recordStart = 0;
    recording = true;
  }

  void feed(const uint16_t* counts, int n) {
    float v[BLOCK + 2];
    while(n > 0) {
      int k = n < 512 ? n : 512;
      int got = decimator.run(counts, k, v);
      for(int i = 0; i < got; i++) { block[filled++] = v[i]; if(filled == BLOCK) { process(); filled = 0; } }
      counts += k; n -= k;
    }
  }

  int low(uint32_t p) const { return lows[p & (RING - 1)]; }
  int high(uint32_t p) const { return highs[p & (RING - 1)]; }

private:
  Settings now;
  float block[BLOCK], heldBeat[BLOCK / 4];
  int   filled = 0, inPoint = 0, skip = 0, meterN = 0;
  float lo = 0, hi = 0, loud = 0, rest = 0, meterSum = 0, meterPeak = 0;
  bool  settled = false;

  void process() {
    mic.push(block, BLOCK);

    // Remove the resting voltage, so changing filters does not cause a thump
    if(!settled) { rest = block[0]; settled = true; }
    float y[BLOCK], newBeat[BLOCK / 4];
    int nb = 0;
    for(int i = 0; i < BLOCK; i++) {
      float x = block[i] - rest, b;
      rest += 0.002f * x;
      if(beat.process(x, b)) newBeat[nb++] = fabsf(b);
      y[i] = listen.process(x);
    }

    // The gain follows the sound before noise reduction. That way background
    // noise on its own stays small on screen instead of being blown up.
    float g = agc.update(y, BLOCK);
    if(!now.autoGain) g = powf(10.0f, now.gainDb / 20.0f);
    gainNow = g;

    reducer.process(y, now.quiet);       // one block late, so the beats wait for it too

    if(recording) {
      for(int i = 0; i < BLOCK; i++) {
        if(skip > 0) { skip--; continue; }
        if(recordStart == 0) recordStart = points;
        if(!recorder.push(y[i])) { recorder.finish(); recording = false; break; }
      }
    }

    for(int i = 0; i < BLOCK; i++) {
      float s = y[i], a = fabsf(s);
      if((i & 3) == 0) loud += heldBeat[i >> 2];
      if(inPoint == 0) { lo = hi = s; }
      else if(s < lo) lo = s;
      else if(s > hi) hi = s;
      if(a > meterPeak) meterPeak = a;
      meterSum += s * s;
      if(++inPoint == PER_POINT) {
        uint32_t p = points & (RING - 1);
        lows[p]  = (int8_t)(softLimit(lo * g) * 100.0f);
        highs[p] = (int8_t)(softLimit(hi * g) * 100.0f);
        heart.push(loud * (4.0f / PER_POINT));
        points = points + 1;
        inPoint = 0; loud = 0;
      }
    }
    for(int i = 0; i < BLOCK / 4; i++) heldBeat[i] = newBeat[i];

    if(++meterN == 16) {                 // four times a second
      level = sqrtf(meterSum / (16 * BLOCK));
      rms = softLimit(level * g);
      peak = softLimit(meterPeak * g);
      meterN = 0; meterSum = meterPeak = 0;
    }
  }
};
