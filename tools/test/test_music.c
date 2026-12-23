// Renders whole sessions of breath sound and checks what the ear would object
// to: ticks, clipping, a sound where there should be none.
//   gcc ... && ./a.out [directory for .wav files]
#include "../../src/c/music.h"
#include <math.h>

#define SECONDS 180
#define SAMPLES ((SECONDS + 1) * SYNTH_RATE)
#define TAPS 127

// All the tones are below 1.8 kHz, so whatever is left above 3 kHz is a tick.
static double loudest_tick(const int16_t *x, int n, int *where) {
  static double h[TAPS];
  if (h[TAPS / 2] == 0) {
    for (int i = 0; i < TAPS; i++) {
      double t = i - TAPS / 2, fc = 3000.0 / SYNTH_RATE;
      double low = t == 0 ? 2 * fc : sin(2 * M_PI * fc * t) / (M_PI * t);
      h[i] = ((t == 0) - low) * (0.42 + 0.5 * cos(2 * M_PI * t / TAPS) + 0.08 * cos(4 * M_PI * t / TAPS));
    }
  }
  double worst = 0;
  for (int i = 0; i + TAPS < n; i++) {
    double y = 0;
    for (int k = 0; k < TAPS; k++) y += h[k] * x[i + k];
    if (fabs(y) > worst) { worst = fabs(y); *where = i; }
  }
  return worst / 32768;
}

static void write_wav(const char *path, const int16_t *x, uint32_t n) {
  FILE *f = fopen(path, "wb");
  if (!f) return;
  uint32_t bytes = n * 2, a = 36 + bytes, r = SYNTH_RATE, br = r * 2, sz = 16;
  uint16_t one = 1, two = 2, bits = 16;
  fwrite("RIFF", 1, 4, f); fwrite(&a, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&sz, 4, 1, f);
  fwrite(&one, 2, 1, f); fwrite(&one, 2, 1, f); fwrite(&r, 4, 1, f); fwrite(&br, 4, 1, f);
  fwrite(&two, 2, 1, f); fwrite(&bits, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&bytes, 4, 1, f);
  fwrite(x, 2, n, f);
  fclose(f);
}

int main(int argc, char **argv) {
  static const struct { const char *name; uint32_t ph[4]; } PATS[] = {
    {"coherent", {5500, 0, 5500, 0}}, {"box", {4000, 4000, 4000, 4000}}, {"4-7-8", {4000, 7000, 8000, 0}},
    {"fastest", {2000, 0, 2000, 0}}, {"slowest", {12000, 12000, 12000, 12000}}, {"odd", {2500, 500, 3500, 500}},
  };
  static int16_t out[SAMPLES];
  static Synth synth;
  int bad = 0;
  for (int kind = BREATH_SHORT; kind <= BREATH_FLOW; kind++)
  for (unsigned p = 0; p < sizeof(PATS) / sizeof(PATS[0]); p++) {
    Music m = {.kind = kind, .last_note = SECONDS * 1000 - 1500, .total = SECONDS * 1000};
    memcpy(m.phase_ms, PATS[p].ph, sizeof(m.phase_ms));
    synth_init(&synth, NULL);
    music_seek(&m, &synth, 0);
    int most = 0, peak = 0, where = 0;
    double energy = 0;
    for (int i = 0; i < SAMPLES; i += SYNTH_BLOCK) {
      music_render(&m, &synth, out + i);
      int n = 0;
      for (int k = 0; k < SYNTH_RINGS; k++) n += synth.ring[k].peak != 0;
      if (n > most) most = n;
    }
    for (int i = 0; i < SAMPLES; i++) {
      if (abs(out[i]) > peak) peak = abs(out[i]);
      energy += (double)out[i] * out[i];
    }
    double tick = loudest_tick(out, SAMPLES, &where);
    bool ends = out[SAMPLES - 1] == 0;
    // All the voices in use would mean that one may have been cut off.
    bool ok = peak < 32000 && tick < 0.001 && most < SYNTH_RINGS && ends && energy > 0;
    printf("%s %-9s peak %.2f, rms %.3f, loudest tick %.5f at %.1f s, voices %d%s\n", kind == BREATH_SHORT ? "short" : "flow ",
           PATS[p].name, peak / 32768.0, sqrt(energy / SAMPLES) / 32768, tick, (double)where / SYNTH_RATE, most, ok ? "" : "  FAIL");
    if (!ok) bad = 1;
    if (argc > 1) {
      char path[300];
      snprintf(path, sizeof(path), "%s/%s%s.wav", argv[1], kind == BREATH_SHORT ? "short-" : "", PATS[p].name);
      write_wav(path, out, 60 * SYNTH_RATE);
    }
  }
  return bad;
}
