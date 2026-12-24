// Synthetic heart sounds and noises for the PC tests
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>
typedef std::vector<float> Sig;
static const double TAU = 6.283185307179586;
static int failures = 0;
#define CHECK(c, ...) do { if(!(c)) { printf("FAIL %s:%d %s  ", __FILE__, __LINE__, #c); printf(__VA_ARGS__); printf("\n"); failures++; } } while(0)

struct Beat { double lub, dub; };          // when each sound is loudest, in seconds
struct HeartOpt { double amp = 0.1, dub = 0.7, jitter = 0.02, vary = 0.1, gap = 0; unsigned seed = 1; };

inline double systole(double bpm) { return 0.446 - 0.0021 * bpm; }   // lub to dub shortens as the heart speeds up

inline Sig heart(double bpm, double secs, HeartOpt o = HeartOpt(), std::vector<Beat>* truth = nullptr, double fs = 4000) {
  Sig x((size_t)(secs * fs), 0.0f);
  std::mt19937 g(o.seed); std::normal_distribution<double> nd(0, 1); std::uniform_real_distribution<double> ud(0, TAU);
  auto sound = [&](double peak, double tau, double f1, double f2, double a) {
    double p1 = ud(g), p2 = ud(g), t0 = peak - tau;
    for(size_t i = (size_t)std::max(0.0, t0 * fs); i < x.size(); i++) {
      double t = i / fs - t0; if(t > 9 * tau) break; if(t < 0) continue;
      x[i] += (float)(a * (t / tau) * exp(1 - t / tau) * 0.5 * (sin(TAU * f1 * t + p1) + sin(TAU * f2 * t + p2)));
    }
  };
  double gap = o.gap > 0 ? o.gap : systole(bpm);
  for(double t = 0.15; t < secs - 0.05; t += 60.0 / bpm * (1 + o.jitter * nd(g))) {
    double v = 1 + o.vary * nd(g);
    sound(t, 0.022, 38, 62, o.amp * v);
    if(o.dub > 0) sound(t + gap, 0.014, 55, 85, o.amp * o.dub * v);
    if(truth) truth->push_back({t, t + gap});
  }
  return x;
}
inline Sig white(double secs, double rms, unsigned seed, double fs = 4000) {
  Sig x((size_t)(secs * fs)); std::mt19937 g(seed); std::normal_distribution<float> nd(0, (float)rms); for(auto& v : x) v = nd(g); return x;
}
inline Sig sine(double f, double secs, double amp, double fs = 4000) {
  Sig x((size_t)(secs * fs)); for(size_t i = 0; i < x.size(); i++) x[i] = (float)(amp * sin(TAU * f * i / fs)); return x;
}
inline Sig add(Sig a, const Sig& b, double k = 1) { for(size_t i = 0; i < a.size() && i < b.size(); i++) a[i] += (float)(k * b[i]); return a; }
inline double rms(const Sig& x, size_t a = 0, size_t b = SIZE_MAX) { double s = 0; b = std::min(b, x.size()); for(size_t i = a; i < b; i++) s += (double)x[i] * x[i]; return sqrt(s / (b - a)); }
inline double dB(double r) { return 20 * log10(r + 1e-30); }
