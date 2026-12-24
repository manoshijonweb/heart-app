// Synthetic heart sounds for PC tests
#pragma once
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>
#include <algorithm>
typedef std::vector<float> Sig;
static const double TAU = 6.283185307179586;
#define CHECK(c, ...) do { if(!(c)) { printf("FAIL %s:%d %s  ", __FILE__, __LINE__, #c); printf(__VA_ARGS__); printf("\n"); failures++; } } while(0)
static int failures = 0;

// jitter: random beat-to-beat timing variation as a fraction of the period
static Sig beats(double bpm, double secs, double amp, double s2 = 0.6, double jitter = 0, unsigned seed = 1, double fs = 4000) {
  Sig x((size_t)(secs * fs), 0.0f);
  std::mt19937 g(seed); std::normal_distribution<double> nd(0, 1);
  auto burst = [&](double t0, double f, double tau, double a) {
    for(size_t i = (size_t)std::max(0.0, t0 * fs); i < x.size(); i++) {
      double t = i / fs - t0; if(t > 10 * tau) break; if(t < 0) continue;
      x[i] += (float)(a * exp(-t / tau) * sin(TAU * f * t));
    }
  };
  for(double t = 0.1; t < secs; t += 60.0 / bpm * (1 + jitter * nd(g))) {
    burst(t, 45, 0.030, amp); burst(t + 0.3, 60, 0.020, amp * s2);
  }
  return x;
}
static Sig noise(double secs, double rms, unsigned seed, double fs = 4000) {
  Sig x((size_t)(secs * fs)); std::mt19937 g(seed); std::normal_distribution<float> nd(0, (float)rms);
  for(auto& v : x) v = nd(g); return x;
}
static Sig sine(double f, double secs, double amp, double fs = 4000) {
  Sig x((size_t)(secs * fs)); for(size_t i = 0; i < x.size(); i++) x[i] = (float)(amp * sin(TAU * f * i / fs)); return x;
}
static double rms(const Sig& x, size_t a = 0) { double s = 0; for(size_t i = a; i < x.size(); i++) s += (double)x[i] * x[i]; return sqrt(s / (x.size() - a)); }
static inline double dB(double r) { return 20 * log10(r + 1e-30); }
