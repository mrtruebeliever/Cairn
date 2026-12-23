#pragma once
#include "config.h"

// Everything Cairn sounds like, as samples: 16 kHz, 16 bits, mono.
//
// The speaker can play notes by itself, but it starts every note's wave again
// at zero and holds it at one level, so a fade is a staircase that ticks at
// each step. Here a tone is one unbroken wave with a smooth level, from the
// attack until it can no longer be heard.

#define SYNTH_RATE  16000
#define SYNTH_BLOCK 32          // samples rendered at a time: 2 ms
#define SYNTH_RINGS 12

typedef struct {
  uint32_t phase, inc;          // a full turn is 2^32
  int32_t peak, amp;            // Q23
  int32_t keep;                 // Q16, what is left after a block
  uint16_t age;                 // blocks since the start, during the attack
} Ring;

typedef struct {
  uint32_t pos;                 // in samples; past the strike it goes round in the ring
  int32_t amp;                  // Q23, 0 when it is still
  uint32_t age, damp;           // blocks since the strike, and when it dies away
} Bowl;

typedef struct {
  int16_t sine[257];
  Ring ring[SYNTH_RINGS];
  Bowl bowl[2];
  const int8_t *strike;         // BOWL_BYTES of strike, then as much that loops
  uint32_t drone_phase;
  int32_t drone_amp;
  int32_t gain, gain_to;        // Q15, over everything
} Synth;

#define BOWL_BYTES 8000

void synth_init(Synth *s, const int8_t *bowl);

// A struck, ringing tone: a soft attack, then a fade that takes `ring_ms`.
void synth_ring(Synth *s, uint8_t midi, uint8_t velocity, uint32_t ring_ms);

// The singing bowl, dying away after `ms`. Needs its sample.
void synth_bowl(Synth *s, uint8_t velocity, uint32_t ms);

// From now on the whole sound fades to silence, or back.
void synth_fade(Synth *s, bool out);

// SYNTH_BLOCK samples. The drone sounds at `drone_vel` (Q8) if that is not 0.
void synth_render(Synth *s, uint8_t drone_midi, int32_t drone_vel, int16_t *out);

// ---------------------------------------------------------------------------
// The breath sounds. BREATH_SHORT is three quick notes up to breathe in, three
// down to breathe out and a bell to hold. BREATH_FLOW is music: a line that
// climbs as you breathe in and comes down as you breathe out, with an echo an
// octave up, over a drone that swells with the breath.
// ---------------------------------------------------------------------------
typedef struct {
  BreathSound kind;
  uint32_t phase_ms[4];
  uint32_t last_note;           // no note or breath starts after this
  uint32_t total;               // silent from here
  uint32_t at;                  // ms rendered so far
  bool fresh;                   // just begun, maybe halfway a breath
} Music;

// Begin, or carry on, at `at` ms into the breathing.
void music_seek(Music *m, Synth *s, uint32_t at);

// The next SYNTH_BLOCK samples.
void music_render(Music *m, Synth *s, int16_t *out);
