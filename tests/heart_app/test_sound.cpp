#include "synth.h"
#include "../../C3_heart_app/sound.h"
#include "../../C3_heart_app/heart.h"
#include "../../C3_heart_app/pipeline.h"

static double decGain(double f) { // through the 32 -> 4 kHz step, in dB
  Decimator d; d.begin(); std::vector<uint16_t> in(32000); for(size_t i = 0; i < in.size(); i++) in[i] = (uint16_t)lrint(1650 + 1000 * sin(TAU * f * i / 32000));
  Sig out(4200); int n = 0; for(size_t i = 0; i < in.size(); i += 100) n += d.run(&in[i], 100, &out[n]); out.resize(n); double m = 0; for(int i = 1000; i < n; i++) m += out[i]; m /= n - 1000; for(auto& v : out) v -= (float)m;
  return dB(rms(out, 1000) / (1000 * VOLTS_PER_COUNT / sqrt(2.0)));
}
static void decimator() {
  Decimator d; d.begin(); std::vector<uint16_t> in(32000, 1650); Sig out(4200); int n = d.run(in.data(), 32000, out.data()); CHECK(abs(n - 4000) <= 12, "%d", n); CHECK(fabs(out[n - 1] - 1650 * VOLTS_PER_COUNT) < 0.002, "%f", out[n - 1]);
  for(double f : {30.0, 200.0, 800.0, 1400.0}) CHECK(fabs(decGain(f)) < 0.5, "%.0f Hz %.2f dB", f, decGain(f));
  for(double f : {2650.0, 3950.0, 5000.0, 8050.0, 12000.0}) CHECK(decGain(f) < -40, "%.0f Hz %.2f dB", f, decGain(f));
}
static double listen(int mode, int top, bool hum, double f) { ListenFilter l; l.configure(mode, top, hum); Sig x = sine(f, 6, 0.5); for(auto& v : x) v = l.process(v); return dB(rms(x, 12000) / rms(sine(f, 6, 0.5))); }
static void listening_modes() {
  for(int top : {100, 200, 400}) { CHECK(fabs(listen(LISTEN_HEART, top, false, 60)) < 1, "top %d at 60: %.1f", top, listen(LISTEN_HEART, top, false, 60)); CHECK(listen(LISTEN_HEART, top, false, top * 2.5) < -25, "top %d", top); CHECK(listen(LISTEN_HEART, top, false, 8) < -30, "rumble"); }
  CHECK(listen(LISTEN_HEART, 400, false, 300) > -1.5, "murmurs"); CHECK(listen(LISTEN_HEART, 200, false, 300) < -10, "normal");
  CHECK(fabs(listen(LISTEN_LUNG, 200, false, 400)) < 1 && listen(LISTEN_LUNG, 200, false, 40) < -25, "lungs"); CHECK(fabs(listen(LISTEN_WIDE, 200, false, 40)) < 1.5 && fabs(listen(LISTEN_WIDE, 200, false, 1200)) < 1.5, "wide");
}
static void hum_filter() {
  for(double f : {49.8, 50.0, 50.2, 99.6, 100.0, 100.4, 150.0}) CHECK(listen(LISTEN_HEART, 200, true, f) < -12, "%.1f Hz %.1f dB", f, listen(LISTEN_HEART, 200, true, f));
  for(double f : {35.0, 42.0, 60.0, 80.0, 120.0}) CHECK(listen(LISTEN_HEART, 200, true, f) > -2.5, "%.0f Hz %.1f dB", f, listen(LISTEN_HEART, 200, true, f));
  CHECK(listen(LISTEN_HEART, 200, false, 50) > -1, "off leaves 50 Hz alone");
}
static Sig reduce(Sig x, int level) { NoiseReducer r; for(size_t i = 0; i + 64 <= x.size(); i += 64) r.process(&x[i], level); return x; }
static void noise_reduction() {
  std::vector<Beat> t; Sig h = heart(66, 16, HeartOpt(), &t), n = white(16, 0.012, 4); ListenFilter a, b; a.configure(LISTEN_HEART, 200, false); b.configure(LISTEN_HEART, 200, false); for(auto& v : h) v = a.process(v); for(auto& v : n) v = b.process(v); Sig x = add(h, n);
  double quietDb[4], beatDb[4];
  for(int L = 0; L < 4; L++) { Sig y = reduce(x, L); double q = 0, p = 0, q0 = 0, p0 = 0; for(auto& k : t) { if(k.lub < 6 || k.dub > 15) continue; size_t g = (size_t)((k.dub + 0.22) * 4000), l = (size_t)((k.lub - 0.01) * 4000); q += pow(rms(y, g + 64, g + 464), 2); q0 += pow(rms(x, g, g + 400), 2); p += pow(rms(y, l + 64, l + 264), 2); p0 += pow(rms(x, l, l + 200), 2); } quietDb[L] = dB(sqrt(q / q0)); beatDb[L] = dB(sqrt(p / p0)); }
  printf("  noise reduction off/low/medium/high: between beats %.1f %.1f %.1f %.1f dB, on beats %.1f %.1f %.1f %.1f dB\n", quietDb[0], quietDb[1], quietDb[2], quietDb[3], beatDb[0], beatDb[1], beatDb[2], beatDb[3]);
  CHECK(fabs(quietDb[0]) < 0.1 && fabs(beatDb[0]) < 0.1, "off changes nothing"); CHECK(quietDb[1] < -4 && quietDb[2] < -10 && quietDb[3] < -16, "quieter between beats"); for(int L = 1; L < 4; L++) CHECK(beatDb[L] > -2.5, "keeps beats, level %d", L);
}
static void auto_gain() {
  AutoGain g; g.reset(); float r = 0; Sig x = heart(60, 14, HeartOpt()); for(size_t i = 0; i + 64 <= x.size(); i += 64) r = g.update(&x[i], 64); float pk = 0; for(float v : x) pk = std::max(pk, fabsf(v)); CHECK(pk * r > 0.35 && pk * r < 0.85, "level %f", pk * r);
  Sig k = heart(60, 1.05, HeartOpt()); for(int i = 0; i < 300; i++) k[i] += (float)(5 * sin(TAU * 40 * i / 4000)); float q = r; for(size_t i = 0; i + 64 <= k.size(); i += 64) q = g.update(&k[i], 64); CHECK(fabs(dB(q / r)) < 3, "knock %f %f", r, q);
  g.reset(); for(int i = 0; i < 600; i++) { float z[64] = {0}; q = g.update(z, 64); } CHECK(std::isfinite(q) && q <= 1000, "silence %f", q);
}
static void recorder() {
  std::vector<int16_t> d(16000); std::vector<uint8_t> s(16000 / 64 + 1); Recorder r; Sig x = sine(60, 3, 0.0005); for(int i = 0; i < 200; i++) x[6000 + i] += 0.8f; r.begin(d.data(), s.data(), 16000); for(float v : x) CHECK(r.push(v), "fits"); r.finish(); double e = 0; for(size_t i = 0; i < 5900; i++) e += pow(r.at(i) - x[i], 2);
  CHECK(r.size() == x.size() && dB(rms(x, 0, 5900) / sqrt(e / 5900)) > 40, "keeps faint detail next to a knock"); CHECK(fabs(r.top() - 0.8) < 0.01, "top %f", r.top());
  r.begin(d.data(), s.data(), 6400); size_t n = 0; for(float v : sine(60, 3, 0.1)) n += r.push(v); r.finish(); CHECK(n == 6400 && r.size() == 6400, "stops when full"); r.begin(d.data(), s.data(), 6400); for(int i = 0; i < 100; i++) r.push(0); r.finish(); CHECK(r.size() == 100 && r.top() > 0, "silence is safe");
}
static void mic_check() {
  auto feed = [](MicCheck& m, double volts, double ac, int blocks) { for(int k = 0; k < blocks; k++) { float b[64]; for(int i = 0; i < 64; i++) b[i] = (float)(volts + ac * sin(TAU * 200 * (k * 64 + i) / 4000)); m.push(b, 64); } };
  MicCheck m; CHECK(m.present, "assume present until measured"); feed(m, 1.24, 0.1, 100); CHECK(m.present && !m.clipping && !m.faint, "normal"); feed(m, 0.003, 0.0, 100); CHECK(!m.present, "unplugged"); feed(m, 1.24, 1.1, 100); CHECK(m.present && m.clipping, "too loud"); feed(m, 1.24, 0.1, 160); CHECK(!m.clipping, "recovers"); feed(m, 1.24, 0.001, 160); CHECK(m.present && m.faint, "very quiet");
}
// The whole chain, from ADC counts to marked trace and recording
static std::vector<uint16_t> adc(const Sig& x) { std::vector<uint16_t> c; for(size_t i = 0; i + 1 < x.size(); i++) for(int k = 0; k < 8; k++) c.push_back((uint16_t)std::min(4095.0, std::max(0.0, 1650 + (x[i] + (x[i + 1] - x[i]) * k / 8.0) / VOLTS_PER_COUNT + 0.5))); return c; }
static Pipeline pipe;
static void whole_chain() {
  std::vector<Beat> truth; Sig x = add(heart(70, 14, HeartOpt(), &truth), white(14, 0.01, 3)); auto c = adc(x); pipe.begin(); Settings s; std::vector<int16_t> d(48000); std::vector<uint8_t> sh(48000 / 64 + 1);
  for(size_t i = 0; i < c.size(); i += 500) { if(i == 96000) { pipe.startRecording(d.data(), sh.data(), 24000); } pipe.configure(s); pipe.feed(&c[i], (int)std::min<size_t>(500, c.size() - i)); }
  CHECK(pipe.points == pipe.heart.total && abs((int)pipe.points - 1400) < 8, "%u %u", pipe.points, pipe.heart.total); pipe.heart.analyze(); CHECK(pipe.heart.verdict == LUB_DUB && abs(pipe.heart.bpm - 70) <= 3, "%d %d", pipe.heart.verdict, pipe.heart.bpm);
  double in = 0, out = 0; int nin = 0, nout = 0; for(uint32_t p = pipe.heart.from + 50; p + 50 < pipe.points; p++) { bool m = false; for(int i = 0; i < pipe.heart.count; i++) m |= p >= pipe.heart.sounds[i].start && p <= pipe.heart.sounds[i].end; double h = pipe.high(p) - pipe.low(p); if(m) { in += h; nin++; } else { out += h; nout++; } }
  CHECK(in / nin > 5 * out / nout, "marked parts of the trace are the loud ones: %.1f vs %.1f", in / nin, out / nout);
  for(int i = 1; i + 1 < pipe.heart.count; i++) { auto& h = pipe.heart.sounds[i]; int best = 0; uint32_t at = 0; for(uint32_t p = h.at - 12; p <= h.at + 12; p++) if(pipe.high(p) - pipe.low(p) > best) { best = pipe.high(p) - pipe.low(p); at = p; } CHECK(at >= h.start && at <= h.end, "loudest point %u outside mark %u..%u", at, h.start, h.end); }
  CHECK(!pipe.recording && pipe.recorder.size() == 24000 && pipe.recordStart > 300, "recorded %zu from %u", pipe.recorder.size(), pipe.recordStart); CHECK(pipe.mic.present, "mic");
}
static void settings_do_not_break_it() {
  Sig x = add(heart(70, 24, HeartOpt()), white(24, 0.01, 3)); auto c = adc(x); pipe.begin(); Settings s; int k = 0; int worst = 0;
  for(size_t i = 0; i < c.size(); i += 512) { if(i % 32768 == 0) { k++; s.mode = k % 3; s.top = k % 2 ? 100 : 400; s.quiet = k % 4; s.autoGain = k % 2; } pipe.configure(s); pipe.feed(&c[i], (int)std::min<size_t>(512, c.size() - i)); }
  pipe.heart.analyze(); CHECK(abs(pipe.heart.bpm - 70) <= 3 && pipe.heart.verdict == LUB_DUB, "beat finding ignores the listening filter: %d", pipe.heart.bpm); for(uint32_t p = pipe.points - 900; p < pipe.points; p++) worst = std::max(worst, std::max(pipe.high(p), -pipe.low(p))); CHECK(worst <= 100, "%d", worst);
  std::vector<uint16_t> zero(320000, 3); pipe.feed(zero.data(), 320000); pipe.heart.analyze(); CHECK(!pipe.mic.present && pipe.heart.bpm == 0, "unplugged: present %d bpm %d", pipe.mic.present, pipe.heart.bpm);
}
int main() {
  decimator(); listening_modes(); hum_filter(); noise_reduction(); auto_gain(); recorder(); mic_check(); whole_chain(); settings_do_not_break_it();
  if(!failures) printf("all sound tests passed\n"); return failures != 0;
}
