#include "music.h"

#define BLOCK_MS (SYNTH_BLOCK * 1000 / SYNTH_RATE)

// Hz * 256 for MIDI 60..107.
#define LOW 60
static const uint32_t FREQ[] = {
  66976, 70959, 75178, 79649, 84385, 89402, 94719, 100351, 106318, 112640, 119338, 126434,
  133952, 141918, 150356, 159297, 168769, 178805, 189437, 200702, 212636, 225280, 238676, 252868,
  267905, 283835, 300713, 318594, 337539, 357610, 378874, 401403, 425272, 450560, 477352, 505737,
  535809, 567670, 601425, 637188, 675077, 715219, 757749, 802807, 850544, 901120, 954703, 1011473,
};

static uint32_t phase_inc(uint8_t midi) {
  if (midi < LOW || midi >= LOW + ARRAY_LENGTH(FREQ)) return 0;
  return (uint32_t)(((uint64_t)FREQ[midi - LOW] << 24) / SYNTH_RATE);
}

// ---------------------------------------------------------------------------
// The synthesizer
// ---------------------------------------------------------------------------
#define FULL       26755        // a sine at velocity 127, as loud as the speaker's own notes
#define ATTACK     16           // blocks
#define SILENT     (3 << 8)     // Q23, below this a ring is over
#define GAIN_STEP  (32768 / 64) // a full fade takes 64 blocks, 128 ms

void synth_init(Synth *s, const int8_t *bowl) {
  memset(s, 0, sizeof(*s));
  for (int i = 0; i <= 256; i++) s->sine[i] = (int16_t)(sin_lookup(i * (TRIG_MAX_ANGLE / 256)) / 2);
  s->strike = bowl;
  s->gain = s->gain_to = 32768;
}

void synth_ring(Synth *s, uint8_t midi, uint8_t velocity, uint32_t ring_ms) {
  uint32_t inc = phase_inc(midi);
  if (!inc || !velocity) return;
  Ring *r = &s->ring[0];
  for (int i = 1; i < SYNTH_RINGS && r->peak; i++) {
    if (s->ring[i].amp < r->amp || !s->ring[i].peak) r = &s->ring[i];
  }
  if (ring_ms < 100) ring_ms = 100;
  // Down to 4 percent, e^-3.2, in ring_ms.
  *r = (Ring){.inc = inc, .peak = (velocity * FULL / 127) << 8,
              .keep = 65536 - (int32_t)(65536 * 32 / 10 * BLOCK_MS / ring_ms)};
}

void synth_bowl(Synth *s, uint8_t velocity, uint32_t ms) {
  if (!s->strike) return;
  Bowl *b = s->bowl[0].amp ? &s->bowl[1] : &s->bowl[0];
  *b = (Bowl){.amp = (velocity * 32767 / 127) << 8, .damp = ms / BLOCK_MS};
}

void synth_fade(Synth *s, bool out) {
  s->gain_to = out ? 0 : 32768;
}

// Adds a sine whose level runs in a straight line from one Q23 value to another.
static uint32_t add_sine(const int16_t *sine, int32_t *mix, uint32_t phase, uint32_t inc, int32_t from, int32_t to) {
  int32_t step = (to - from) / SYNTH_BLOCK;
  for (int i = 0; i < SYNTH_BLOCK; i++, phase += inc, from += step) {
    const int16_t *p = &sine[phase >> 24];
    int32_t v = p[0] + (((p[1] - p[0]) * (int32_t)(phase >> 16 & 0xFF)) >> 8);
    mix[i] += (v * (from >> 8)) >> 15;
  }
  return phase;
}

static int32_t scale(int32_t amp, int32_t keep) {
  return (int32_t)(((int64_t)amp * keep) >> 16);
}

void synth_render(Synth *s, uint8_t drone_midi, int32_t drone_vel, int16_t *out) {
  int32_t mix[SYNTH_BLOCK] = {0};

  for (int k = 0; k < SYNTH_RINGS; k++) {
    Ring *r = &s->ring[k];
    if (!r->peak) continue;
    int32_t to;
    if (r->age < ATTACK) {
      // Half a cosine, from nothing to the peak.
      r->age++;
      int32_t rise = 32767 - s->sine[(64 + r->age * 128 / ATTACK) & 0xFF];
      to = (int32_t)(((int64_t)r->peak * rise) >> 16);
    } else {
      to = scale(r->amp, r->keep);
      if (to < SILENT) to = 0;
    }
    r->phase = add_sine(s->sine, mix, r->phase, r->inc, r->amp, to);
    r->amp = to;
    if (!to) r->peak = 0;
  }

  int32_t drone_to = drone_vel * FULL / 127;     // Q8 velocity, so Q23 already
  if (drone_to || s->drone_amp) {
    s->drone_phase = add_sine(s->sine, mix, s->drone_phase, phase_inc(drone_midi), s->drone_amp, drone_to);
    s->drone_amp = drone_to;
  }

  for (int k = 0; k < 2; k++) {
    Bowl *b = &s->bowl[k];
    if (!b->amp) continue;
    // The strike and the first of the ring as recorded; then 0.72 a half second,
    // and 0.05 once its time is up.
    b->age++;
    int32_t to = b->age > b->damp ? scale(b->amp, 64755) : b->age > 375 ? scale(b->amp, 65450) : b->amp;
    if (to < SILENT) to = 0;
    int32_t amp = b->amp, step = (to - amp) / SYNTH_BLOCK;
    for (int i = 0; i < SYNTH_BLOCK; i++, amp += step) {
      mix[i] += (s->strike[b->pos] * (amp >> 8)) >> 7;
      if (++b->pos == 2 * BOWL_BYTES) b->pos = BOWL_BYTES;
    }
    b->amp = to;
  }

  int32_t gain = s->gain, to = gain;
  if (to < s->gain_to) to = to + GAIN_STEP > s->gain_to ? s->gain_to : to + GAIN_STEP;
  if (to > s->gain_to) to = to - GAIN_STEP < s->gain_to ? s->gain_to : to - GAIN_STEP;
  for (int i = 0; i < SYNTH_BLOCK; i++) {
    int32_t v = mix[i];
    v = v > 32767 ? 32767 : v < -32767 ? -32767 : v;
    out[i] = (int16_t)((v * (gain + (to - gain) * i / SYNTH_BLOCK)) >> 15);
  }
  s->gain = to;
}

// ---------------------------------------------------------------------------
// The breath sounds
// ---------------------------------------------------------------------------

// Four chords in turn, one a breath, climbing. All of them share notes with
// their neighbours, and none goes below A4: the speaker hardly moves air there.
#define DEGREES 6
static const uint8_t CHORDS[4][DEGREES] = {
  {69, 72, 76, 79, 84, 88},   // Am7
  {69, 72, 77, 79, 84, 89},   // Fadd9
  {72, 76, 79, 81, 86, 91},   // C6/9
  {69, 74, 79, 81, 86, 91},   // Gsus over A
};
static const uint8_t DRONE[4] = {69, 72, 72, 74};

#define LINE_VEL   62
#define DRONE_VEL  26
#define ECHO_VEL   15
#define LATE       600        // carrying on, a note missed by less than this is still played
#define TAIL       2500       // the drone sinks away over the last of it

// The breath's shape, 0..1000, like the tide's.
static int32_t swell(uint32_t p, uint32_t len) {
  return (TRIG_MAX_RATIO - cos_lookup((int32_t)((uint64_t)p * (TRIG_MAX_ANGLE / 2) / len))) * 500 / TRIG_MAX_RATIO;
}

// Is `t` in this block? Also when it has only just gone by as the music begins.
static bool due(const Music *m, uint32_t t) {
  if (t >= m->last_note) return false;
  return t < m->at + BLOCK_MS && (t >= m->at || (m->fresh && t + LATE > m->at));
}

// Always the same notes, so they can be told apart with your eyes closed.
static void play_short(const Music *m, Synth *s, int phase, uint32_t start) {
  static const uint8_t IN[3] = {69, 76, 81}, IN_VEL[3] = {40, 48, 58};
  static const uint8_t OUT[3] = {81, 76, 69}, OUT_VEL[3] = {50, 46, 44};
  if (phase & 1) {
    if (!due(m, start)) return;
    synth_ring(s, 79, 40, 700);
    synth_ring(s, 91, 9, 400);
    return;
  }
  for (int i = 0; i < 3; i++) {
    if (!due(m, start + i * (phase ? 190 : 130))) continue;
    synth_ring(s, phase ? OUT[i] : IN[i], phase ? OUT_VEL[i] : IN_VEL[i], i == 2 ? 1300 : 700);
  }
}

static void play_line(const Music *m, Synth *s, int phase, uint32_t start, const uint8_t *chord) {
  // Slow breaths get more notes, never closer together than ~0.8 s.
  uint32_t len = m->phase_ms[phase];
  int notes = (int)(len / 1050);
  notes = notes < 2 ? 2 : notes > 5 ? 5 : notes;
  uint32_t step = len / notes, ring = step * 2 - 80;
  if (ring > 2400) ring = 2400;
  for (int i = 0; i < notes; i++) {
    uint32_t t = start + i * step;
    uint8_t midi = chord[phase == 0 ? i : notes - 1 - i];
    if (due(m, t)) synth_ring(s, midi, phase == 0 ? LINE_VEL : LINE_VEL - 8, ring);
    if (!(i & 1) && due(m, t + step / 2)) synth_ring(s, midi < 82 ? midi + 12 : midi, ECHO_VEL, ring > 1600 ? 1600 : ring);
  }
}

void music_seek(Music *m, Synth *s, uint32_t at) {
  m->at = at / BLOCK_MS * BLOCK_MS;    // phases are whole tenths, so they start with a block
  m->fresh = true;
  s->gain = 0;
  synth_fade(s, false);
}

void music_render(Music *m, Synth *s, int16_t *out) {
  uint32_t cycle = m->phase_ms[0] + m->phase_ms[1] + m->phase_ms[2] + m->phase_ms[3];
  int32_t drone = 0;
  int bar = 0;
  if (cycle && m->at < m->total) {
    uint32_t breath = m->at / cycle * cycle, start = breath;
    bar = (int)(m->at / cycle) & 3;
    int p = 0;
    while (p < 3 && m->at >= start + m->phase_ms[p]) start += m->phase_ms[p++];
    uint32_t t = m->at - start, len = m->phase_ms[p];
    if (m->kind == BREATH_SHORT) play_short(m, s, p, start);
    else if (!(p & 1)) play_line(m, s, p, start, CHORDS[bar]);
    // The drone breathes along: up, held, down, silent.
    if (m->kind == BREATH_FLOW && p < 3 && len && breath < m->last_note) {
      int32_t full = p == 0 ? swell(t, len) : p == 1 ? 1000 : swell(len - t, len);
      if (m->at + TAIL > m->total) full = full * (int32_t)(m->total - m->at) / TAIL;
      drone = full * DRONE_VEL * 256 / 1000;
    }
  }
  m->fresh = false;
  if (m->at >= m->total) synth_fade(s, true);
  synth_render(s, DRONE[bar], drone, out);
  m->at += BLOCK_MS;
}
