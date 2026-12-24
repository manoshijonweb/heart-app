#include "synth.h"
#include "../C3_heartbeat/dsp.h"

static double bandGainDb(FilterMode m, double f) {
  BandFilter b; b.configure(m, 4000); Sig x = sine(f, 4, 0.5);
  for(auto& v : x) v = b.process(v);
  return dB(rms(x, 8000) / (0.5 / sqrt(2.0)));
}
static void heart_band() {
  double g60 = bandGainDb(MODE_HEART, 60), g5 = bandGainDb(MODE_HEART, 5), g600 = bandGainDb(MODE_HEART, 600);
  CHECK(g60 >= 0 && g60 <= 7, "%f", g60); CHECK(g5 < -30, "%f", g5); CHECK(g600 < -30, "%f", g600);
}
struct Old { // the original sketch's biquad
  float b0,b1,b2,a1,a2,z1=0,z2=0;
  Old(bool hp, float fc, float Q) { float w=2.0f*3.1415926535897932f*fc/4000, c=cosf(w), al=sinf(w)/(2.0f*Q), a0=1.0f+al;
    if(hp){b0=(1.0f+c)/2.0f/a0;b1=-(1.0f+c)/a0;} else {b0=(1.0f-c)/2.0f/a0;b1=(1.0f-c)/a0;} b2=b0;a1=-2.0f*c/a0;a2=(1.0f-al)/a0; }
  float p(float x){float y=b0*x+z1;z1=b1*x-a1*y+z2;z2=b2*x-a2*y;return y;}
};
static void lung_wide_unchanged() {
  for(int k = 0; k < 2; k++) {
    float lo = k ? 20 : 100, hi = k ? 1500 : 1000;
    Old a(true,lo,0.5412f), b(true,lo,1.3066f), c(false,hi,0.5412f), d(false,hi,1.3066f);
    BandFilter f; f.configure(k ? MODE_WIDE : MODE_LUNG, 4000);
    double worst = 0;
    for(float v : noise(2, 0.1, 3)) worst = std::max(worst, (double)fabsf(f.process(v) - d.p(c.p(b.p(a.p(v))))));
    CHECK(worst < 1e-6, "mode %d diff %g", k, worst);
  }
}
static float runGain(AutoGain& g, const Sig& x) { float r = 0; for(size_t i = 0; i + 64 <= x.size(); i += 64) r = g.update(&x[i], 64); return r; }
static void autogain_settles() {
  for(double bpm : {45.0, 72.0, 140.0}) {
    AutoGain g; g.reset(); Sig x = beats(bpm, 15, 0.002); float r = runGain(g, x);
    float pk = 0; for(float v : x) pk = std::max(pk, fabsf(v));
    CHECK(pk * r > 0.35 && pk * r < 0.75, "bpm %f level %f", bpm, pk * r);
  }
}
static void autogain_ignores_bump() {
  AutoGain g; g.reset(); float before = runGain(g, beats(72, 10, 0.002));
  Sig x = beats(72, 1.05, 0.002); for(int i = 0; i < 200; i++) x[i] += 0.1f * (float)sin(TAU * 40 * i / 4000);
  float after = runGain(g, x);
  CHECK(fabs(dB(after / before)) < 3, "%f -> %f", before, after);
}
static void autogain_silence() {
  AutoGain g; g.reset(); float start = runGain(g, Sig(64, 0.f)); float r = runGain(g, Sig(40000, 0.f));
  CHECK(std::isfinite(r) && r <= 1000 && r <= start * 1.01f, "%f", r);
}
struct Rec { std::vector<int16_t> d; std::vector<uint8_t> s; Recorder r; size_t took = 0;
  Rec(const Sig& x, size_t cap) : d(cap), s(cap / 64 + 1) { CHECK(r.begin(d.data(), s.data(), cap), "begin"); for(float v : x) { if(!r.push(v)) break; took++; } r.finish(); } };
static void recorder_keeps_quiet_detail() {
  Sig x = sine(60, 3, 0.0005); Rec q(x, 16000); double e = 0;
  CHECK(q.r.size() == x.size(), "%zu", q.r.size());
  for(size_t i = 0; i < x.size(); i++) e += pow(q.r.at(i) - x[i], 2);
  double snr = dB(rms(x) / sqrt(e / x.size())); CHECK(snr > 40, "%f", snr);
}
static void recorder_full_and_partial() {
  Sig x = sine(60, 3, 0.1); Rec a(x, 6400); CHECK(a.r.size() == 6400 && a.took == 6400, "%zu %zu", a.r.size(), a.took);
  Sig y(x.begin(), x.begin() + 100); Rec b(y, 6400); CHECK(b.r.size() == 100, "%zu", b.r.size());
  CHECK(fabs(b.r.at(99) - y[99]) < 1e-4, "%f %f", b.r.at(99), y[99]);
  Rec z(Sig(8000, 0.f), 8000); CHECK(std::isfinite(z.r.playbackGain()) && z.r.at(5) == 0, "silence");
}
static void recorder_knock() {
  Sig x = beats(72, 20, 0.002); for(int i = 0; i < 200; i++) x[30000 + i] += 0.5f * (float)sin(TAU * 40 * i / 4000);
  Rec q(x, 80000); std::vector<double> pk;
  for(double t = 0.1; t + 0.2 < 20; t += 60.0 / 72) { double m = 0; for(int i = 0; i < 800; i++) m = std::max(m, (double)fabsf(q.r.at((size_t)(t * 4000) + i) * q.r.playbackGain())); pk.push_back(m); }
  std::sort(pk.begin(), pk.end()); double med = pk[pk.size() / 2]; CHECK(med > 0.3 && med < 0.9, "%f", med);
}
static void soft_limit() {
  CHECK(softLimit(0.5f) == 0.5f, "%f", softLimit(0.5f));
  for(float v : {0.9f, 1.f, 5.f, 100.f}) { CHECK(fabsf(softLimit(v)) <= 1 && softLimit(-v) == -softLimit(v), "%f", v); }
  CHECK(softLimit(1.f) < softLimit(2.f), "monotonic");
}
static void speaker_shift() {
  SpeakerShift s; Sig x = sine(60, 1, 0.5, 16000); for(auto& v : x) v = s.process(v);
  double tot = 0, in = 0; for(int f = 0; f < 2000; f += 2) { double a = 0, b = 0; for(size_t i = 0; i < 8000; i++) { a += x[i] * cos(TAU * f * i / 16000); b += x[i] * sin(TAU * f * i / 16000); } double p = a * a + b * b; tot += p; if(f >= 300 && f <= 500) in += p; }
  CHECK(in / tot > 0.9, "%f", in / tot);
}
static bool micSeen(MicCheck& m, int secs, int kind) { // 0 = stuck, 1 = real mic noise, 2 = stuck with rare glitches
  std::mt19937 g(5); int32_t b[256];
  for(int k = 0; k < secs * 63; k++) { for(int i = 0; i < 256; i++) b[i] = kind == 1 ? (int32_t)(g() % 2000) * 256 : (kind == 2 && i == 7) ? 0 : -1; m.push(b, 256); }
  return m.present;
}
static void mic_check() {
  MicCheck m; CHECK(m.present, "assume present until measured");
  CHECK(!micSeen(m, 2, 0), "stuck line"); CHECK(micSeen(m, 2, 1), "reconnected"); CHECK(!micSeen(m, 2, 2), "glitches");
}
int main() {
  mic_check();
  heart_band(); lung_wide_unchanged(); autogain_settles(); autogain_ignores_bump(); autogain_silence();
  recorder_keeps_quiet_detail(); recorder_full_and_partial(); recorder_knock(); soft_limit(); speaker_shift();
  if(!failures) printf("all dsp tests passed\n"); return failures != 0;
}
