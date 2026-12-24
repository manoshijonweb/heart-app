#include "synth.h"
#include "../C3_heartbeat/dsp.h"
#include "../C3_heartbeat/heart_rate.h"

static Sig band(Sig x) { BandFilter b; b.configure(MODE_HEART, 4000); for(auto& v : x) v = b.process(v); return x; }
static HeartRate run(const Sig& x) { static HeartRate h; h.reset(); for(float v : band(x)) h.push(v); return h; }
static Sig add(Sig a, const Sig& b) { for(size_t i = 0; i < a.size() && i < b.size(); i++) a[i] += b[i]; return a; }
static void expectBpm(const char* n, const Sig& x, double want, double tol) {
  HeartRate h = run(x); bool ok = h.compute(); CHECK(ok && fabs(h.bpm - want) <= tol, "%s want %.0f got ok=%d %d q=%.2f", n, want, ok, h.bpm, h.quality);
}
static void expectNone(const char* n, const Sig& x) {
  HeartRate h = run(x); bool ok = h.compute(); CHECK(!ok && h.bpm == 0 && std::isfinite(h.quality) && h.quality >= 0 && h.quality <= 1, "%s ok=%d %d q=%.2f", n, ok, h.bpm, h.quality);
}
// Once-a-second readings, as on the board. level(t) scales the noise over time.
struct Tally { int right = 0, wrong = 0, total = 0; };
template<class F> static Tally readings(double bpm, double nrms, F level) {
  Tally r;
  for(unsigned s = 0; s < 15; s++) {
    Sig x = noise(30, nrms, s + 100);
    for(size_t i = 0; i < x.size(); i++) x[i] *= (float)level(i / 4000.0);
    if(bpm > 0) x = add(x, beats(bpm, 30, 0.002, 0.6, 0.03, s));
    x = band(x); static HeartRate h; h.reset();
    for(size_t i = 0; i < x.size(); i++) { h.push(x[i]);
      if(i % 4000 == 3999 && i > 24000) { r.total++; if(h.compute()) { if(bpm > 0 && fabs(h.bpm - bpm) <= 6) r.right++; else r.wrong++; } } }
  }
  return r;
}
static void changing_noise() {
  for(double k : {1.5, 2.0, 3.0}) { Tally t = readings(0, 0.001, [=](double s) { return s < 12 ? 1.0 : k; });
    CHECK(t.wrong * 100 <= t.total * 2, "step x%.1f false %d/%d", k, t.wrong, t.total); }
  for(double k : {0.3, 0.5}) { Tally t = readings(0, 0.001, [=](double s) { return 1 + k * sin(TAU * 0.25 * s); });
    CHECK(t.wrong * 100 <= t.total * 3, "breathing %.1f false %d/%d", k, t.wrong, t.total); }
  Tally t = readings(75, 0.001, [](double s) { return 1 + 0.5 * sin(TAU * 0.25 * s); });
  CHECK(t.wrong * 100 <= t.total * 2 && t.right * 2 >= t.total, "75 in breathing noise right %d wrong %d of %d", t.right, t.wrong, t.total);
}
// Too fast to measure: show nothing rather than half the rate
static void too_fast() {
  for(double b : {200, 210, 230}) { HeartRate h = run(beats(b, 10, 0.002, 0.0)); bool ok = h.compute(); CHECK(!ok, "%.0f shown as %d", b, h.bpm); }
}
int main() {
  changing_noise(); too_fast();
  for(double b : {45, 60, 120, 170}) expectBpm("range", beats(b, 10, 0.002), b, 4);
  for(double b : {50, 72, 100, 150}) expectBpm("known", beats(b, 10, 0.002), b, 3);
  expectBpm("equal_s1_s2", beats(60, 10, 0.002, 1.0), 60, 3);
  expectBpm("equal_s1_s2 50", beats(50, 10, 0.002, 1.0), 50, 3);
  Sig b72 = beats(72, 10, 0.002);
  for(unsigned s = 0; s < 20; s++) expectBpm("noisy", add(b72, noise(10, rms(b72) / sqrt(10.0), s)), 72, 4);
  int hit = 0; for(unsigned s = 0; s < 20; s++) { HeartRate h = run(beats(72, 10, 0.002, 0.6, 0.04, s)); if(h.compute() && abs(h.bpm - 72) <= 6) hit++; }
  CHECK(hit >= 18, "irregular_timing %d/20", hit);
  expectNone("zeros", Sig(40000, 0.f));
  int falsePos = 0; for(unsigned s = 0; s < 300; s++) { HeartRate h = run(noise(10, 0.001, s)); if(h.compute()) falsePos++; if(s < 10) expectNone("noise", noise(10, 0.001, s)); }
  CHECK(falsePos <= 3, "noise false positives %d/300", falsePos);
  expectNone("hum50", sine(50, 10, 0.01)); expectNone("hum60", sine(60, 10, 0.01)); expectNone("hum100", sine(100, 10, 0.01));
  expectNone("needs_data", beats(72, 4.5, 0.002));
  Sig x = beats(72, 11, 0.002); for(int i = 0; i < 200; i++) x[4000 + i] += 0.1f * (float)sin(TAU * 40 * i / 4000);
  expectBpm("recovers", x, 72, 4);
  Sig y = beats(72, 10, 0.002); for(int i = 0; i < 200; i++) y[24000 + i] += 0.1f * (float)sin(TAU * 40 * i / 4000);
  expectBpm("bump_inside_window", y, 72, 4);
  printf("noise false positives %d/300, irregular timing %d/20\n", falsePos, hit);
  if(!failures) printf("all heart rate tests passed\n"); return failures != 0;
}
