#include "synth.h"
#include "../../C3_heart_app/sound.h"
#include "../../C3_heart_app/heart.h"

static HeartFinder finder;
// Runs audio through the beat filter exactly as the board does
struct Feeder { BeatFilter f; float acc = 0; int n = 0; Feeder(bool hum = true) { f.configure(hum); }
  void push(float x) { float v; if(f.process(x, v)) { acc += fabsf(v); if(++n == 10) { finder.push(acc / 10); acc = 0; n = 0; } } } };
static void run(const Sig& x) { finder.reset(); Feeder f; for(float v : x) f.push(v); finder.analyze(); }

struct Score { int hit = 0, miss = 0, swapped = 0, extra = 0; };
// Compares the marked sounds with the truth. 15 ms is the filters' delay.
static Score score(const std::vector<Beat>& truth, double tol = 0.045) {
  Score s; std::vector<int> used(finder.count, 0); double t0 = finder.from / 100.0 + 0.3, t1 = finder.total / 100.0 - 0.3;
  for(auto& b : truth) for(int k = 0; k < 2; k++) {
    double t = (k ? b.dub : b.lub) + 0.015; if(t < t0 || t > t1) continue;
    int best = -1; for(int i = 0; i < finder.count; i++) if(fabs(finder.sounds[i].at / 100.0 - t) <= tol) best = i;
    if(best < 0) s.miss++; else { used[best] = 1; if(finder.sounds[best].kind == (k ? SOUND_DUB : SOUND_LUB)) s.hit++; else s.swapped++; }
  }
  for(int i = 0; i < finder.count; i++) { double t = finder.sounds[i].at / 100.0; if(!used[i] && t > t0 && t < t1) s.extra++; }
  return s;
}
static void rates() {
  for(double b : {45, 50, 60, 72, 85, 100, 120, 150, 170}) for(unsigned s = 0; s < 6; s++) {
    HeartOpt o; o.seed = s + 1; run(heart(b, 12, o));
    CHECK(finder.verdict != NO_BEAT && fabs(finder.bpm - b) <= 4, "%.0f BPM seed %u: got %d q=%.2f", b, s, finder.bpm, finder.quality);
  }
}
static void marks_lub_and_dub() {
  for(double b : {50, 60, 72, 90, 105}) for(double d : {0.4, 0.7, 1.0, 1.4}) {
    Score t; int pair = 0; const int N = 8;
    for(unsigned s = 0; s < N; s++) { HeartOpt o; o.dub = d; o.seed = s + 10; std::vector<Beat> truth; run(heart(b, 12, o, &truth)); if(finder.verdict == LUB_DUB) pair++; Score q = score(truth); t.hit += q.hit; t.miss += q.miss; t.swapped += q.swapped; t.extra += q.extra; }
    int all = t.hit + t.miss + t.swapped;
    CHECK(pair == N && t.hit >= 0.95 * all && t.extra <= 0.03 * all, "%.0f BPM dub %.1f: pair %d/%d hit %d miss %d swapped %d extra %d", b, d, pair, N, t.hit, t.miss, t.swapped, t.extra);
  }
}
static void marks_in_noise() {
  Score t; int pair = 0, right = 0; const int N = 40;
  for(unsigned s = 0; s < N; s++) { HeartOpt o; o.seed = s; std::vector<Beat> truth; Sig x = heart(60 + s, 12, o, &truth); run(add(x, white(12, 0.07, s + 500)));
    if(finder.verdict == LUB_DUB) pair++; if(fabs(finder.bpm - (60.0 + s)) <= 4) right++; Score q = score(truth); t.hit += q.hit; t.miss += q.miss; t.swapped += q.swapped; t.extra += q.extra; }
  int all = t.hit + t.miss + t.swapped;
  CHECK(right >= 0.9 * N && pair >= 0.85 * N && t.hit >= 0.85 * all && t.swapped <= 0.05 * all, "right %d pair %d of %d, hit %d miss %d swapped %d extra %d of %d", right, pair, N, t.hit, t.miss, t.swapped, t.extra, all);
}
static void one_sound_is_not_lub_dub() {
  int pair = 0, steady = 0; const int N = 30;
  for(unsigned s = 0; s < N; s++) { HeartOpt o; o.dub = 0; o.seed = s; run(add(heart(55 + 2 * s, 12, o), white(12, 0.03, s + 50))); pair += finder.verdict == LUB_DUB; steady += finder.verdict == STEADY_BEAT; }
  CHECK(pair <= 1 && steady >= N - 3, "lub-dub %d, steady %d of %d", pair, steady, N);
  for(unsigned s = 0; s < 6; s++) { HeartOpt o; o.gap = 0.62; o.seed = s; run(heart(43, 12, o)); CHECK(finder.verdict != LUB_DUB, "sounds 0.62 s apart are not lub and dub"); }
}
// Looks twice a second, with the display lock, as on the board
struct Tally { int shown = 0, wrong = 0, right = 0, total = 0; };
static void watch(const Sig& x, double bpm, Tally& t) {
  finder.reset(); BeatLock lock; Feeder f;
  for(size_t i = 0; i < x.size(); i++) { f.push(x[i]); if(i % 2000 == 1999) { finder.analyze(); lock.update(finder.bpm, finder.verdict, finder.quality); if(i > 28000) { t.total++; if(lock.bpm) { t.shown++; if(bpm > 0 && fabs(lock.bpm - bpm) <= 6) t.right++; else t.wrong++; } } } }
}
static Sig shape(Sig x, double (*f)(double, double), double k) { for(size_t i = 0; i < x.size(); i++) x[i] *= (float)f(i / 4000.0, k); return x; }
static void noise_is_not_a_heartbeat() {
  struct Case { const char* name; Sig (*make)(unsigned); };
  static const Case cases[] = {
    {"white noise", [](unsigned s) { return white(40, 0.1, s); }},
    {"noise getting louder", [](unsigned s) { return shape(white(40, 0.05, s), [](double t, double) { return t < 15 ? 1.0 : 2.0; }, 0); }},
    {"breathing", [](unsigned s) { return shape(white(40, 0.05, s), [](double t, double) { return 1 + 0.5 * sin(TAU * 0.25 * t); }, 0); }},
    {"mains hum", [](unsigned s) { return add(add(sine(50.1, 40, 0.1), sine(100.2, 40, 0.1)), white(40, 0.01, s)); }},
    {"fan", [](unsigned s) { return add(add(sine(47.4, 40, 0.05), sine(57.9, 40, 0.05)), white(40, 0.05, s)); }},
    {"two fans", [](unsigned s) { Sig x = white(40, 0.03, s); double f[5] = {47.4, 48.7, 57.5, 58.4, 45.7}, a[5] = {0.0095, 0.0105, 0.0077, 0.0069, 0.0077}; for(int k = 0; k < 5; k++) x = add(x, sine(f[k] + 0.13 * s, 40, 3 * a[k])); return x; }},
    {"WiFi ticks", [](unsigned s) { Sig x = white(40, 0.02, s); for(double t = 0; t < 39.9; t += 0.1024) for(int i = 0; i < 12; i++) x[(size_t)(t * 4000) + i] += 0.1f; return x; }},
    {"random taps", [](unsigned s) { Sig x = white(40, 0.02, s); std::mt19937 g(s); std::exponential_distribution<double> e(0.8); for(double t = e(g); t < 39; t += 0.15 + e(g)) for(int i = 0; i < 400; i++) x[(size_t)(t * 4000) + i] += (float)(0.3 * exp(-i / 60.0) * sin(TAU * 60 * i / 4000)); return x; }},
  };
  for(auto& c : cases) { Tally t; for(unsigned s = 0; s < 12; s++) watch(c.make(s + 1), 0, t); printf("  %-22s false heartbeat %.1f%% of the time\n", c.name, 100.0 * t.shown / t.total); CHECK(t.shown <= 0.02 * t.total, "%s: %d/%d", c.name, t.shown, t.total); }
}
static void steady_display() {
  Tally t; for(unsigned s = 0; s < 10; s++) { HeartOpt o; o.seed = s; o.jitter = 0.04; o.vary = 0.25; watch(add(heart(66, 40, o), white(40, 0.05, s + 9)), 66, t); }
  CHECK(t.right >= 0.95 * t.total && t.wrong == 0, "right %d wrong %d of %d", t.right, t.wrong, t.total);
}
static void too_fast_and_too_short() {
  for(double b : {205, 220, 240}) { HeartOpt o; o.dub = 0; o.jitter = 0.01; run(heart(b, 12, o)); CHECK(finder.bpm == 0, "%.0f shown as %d", b, finder.bpm); }
  run(heart(72, 4.5)); CHECK(finder.bpm == 0 && !finder.ready(), "needs 5 s"); run(heart(72, 6)); CHECK(finder.ready() && abs(finder.bpm - 72) <= 4, "after 6 s: %d", finder.bpm);
  run(Sig(48000, 0.f)); CHECK(finder.bpm == 0 && finder.count == 0 && std::isfinite(finder.quality) && std::isfinite(finder.contrast), "silence");
}
static void knock() {
  HeartOpt o; std::vector<Beat> truth; Sig x = heart(72, 12, o, &truth); for(int i = 0; i < 400; i++) x[30000 + i] += (float)(3 * sin(TAU * 40 * i / 4000)); run(x);
  CHECK(abs(finder.bpm - 72) <= 4 && finder.verdict == LUB_DUB, "%d verdict %d", finder.bpm, finder.verdict);
}
static void details() {
  std::vector<Beat> truth; run(heart(72, 12, HeartOpt(), &truth));
  CHECK(fabs(finder.gap / 100 - systole(72)) < 0.03, "gap %.1f", finder.gap); CHECK(fabs(finder.period / 100 - 60.0 / 72) < 0.03, "period %.1f", finder.period); CHECK(finder.contrast > 4, "contrast %.1f", finder.contrast);
  for(int i = 0; i < finder.count; i++) { auto& h = finder.sounds[i]; int len = h.end - h.start; CHECK(h.start <= h.at && h.at <= h.end && len >= 4 && len <= 26 && h.level > 20, "sound %d: %u %u %u level %d", i, h.start, h.at, h.end, h.level); if(i) CHECK(h.at > finder.sounds[i - 1].at && h.start >= finder.sounds[i - 1].end, "in order, not overlapping at %d", i); }
}
// The same beat must keep its place as the window moves on
static void stable_marks() {
  Sig x = heart(75, 20); finder.reset(); Feeder f; std::vector<uint32_t> before; int moved = 0, checked = 0;
  for(size_t i = 0; i < x.size(); i++) { f.push(x[i]); if(i > 40000 && i % 2000 == 1999) { finder.analyze(); std::vector<uint32_t> now; for(int k = 0; k < finder.count; k++) now.push_back(finder.sounds[k].at);
    for(uint32_t b : before) if(b > finder.from + 60) { checked++; int d = 99; for(uint32_t n : now) d = std::min(d, abs((int)(n - b))); if(d > 1) moved++; } before = now; } }
  CHECK(checked > 100 && moved == 0, "%d of %d moved", moved, checked);
}
static void lock_rules() {
  BeatLock l; l.update(72, LUB_DUB, 0.7f); l.update(73, LUB_DUB, 0.7f); CHECK(l.bpm == 0, "waits for three"); l.update(72, LUB_DUB, 0.7f); CHECK(l.bpm == 72 && l.verdict == LUB_DUB, "%d", l.bpm);
  l.update(0, NO_BEAT, 0); CHECK(l.bpm == 72, "holds briefly"); for(int i = 0; i < 4; i++) l.update(0, NO_BEAT, 0); CHECK(l.bpm == 0 && l.verdict == NO_BEAT, "then lets go");
  l.update(72, LUB_DUB, 0.7f); l.update(110, LUB_DUB, 0.7f); l.update(60, STEADY_BEAT, 0.7f); CHECK(l.bpm == 0, "disagreeing looks show nothing");
  BeatLock w; int shownAt = 0; for(int i = 1; i <= 12; i++) { w.update(66, LUB_DUB, 0.4f); if(w.bpm && !shownAt) shownAt = i; } CHECK(shownAt == 8, "a weak rhythm has to last 4 s, shown after %d looks", shownAt);
  w.update(66, LUB_DUB, 0.36f); CHECK(w.bpm == 66, "and is then held");
}
static void sound_log() {
  SoundLog g; g.clear(); HeartSound a[3] = {{100, 105, 110, 1, 90}, {130, 135, 140, 2, 60}, {900, 905, 910, 1, 90}}; g.merge(a, 3, 0);
  HeartSound b[2] = {{901, 906, 911, 1, 95}, {931, 936, 940, 2, 50}}; g.merge(b, 2, 500);
  CHECK(g.n == 4 && g.s[1].at == 135 && g.s[2].at == 906 && g.s[3].at == 936, "n %d", g.n);
  for(uint32_t i = 0; i < 400; i++) { HeartSound c = {1000 + i * 50, 1005 + i * 50, 1010 + i * 50, 1, 9}; g.merge(&c, 1, 1000 + i * 50 - 40); } CHECK(g.n <= SoundLog::MAX, "bounded");
}
int main() {
  rates(); marks_lub_and_dub(); marks_in_noise(); one_sound_is_not_lub_dub(); noise_is_not_a_heartbeat(); steady_display(); too_fast_and_too_short(); knock(); details(); stable_marks(); lock_rules(); sound_log();
  if(!failures) printf("all heart tests passed\n"); return failures != 0;
}
