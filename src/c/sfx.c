#include "sfx.h"
#include "music.h"
#include "settings.h"

#define SFX_N(a) (sizeof(a) / sizeof((a)[0]))

// Volume per Sound level (Off/Soft/Normal/Loud). This goes to the speaker as it
// is; the tones keep their own velocities at every level. They used to be
// scaled as well, which counted the setting twice and left Soft nearly mute.
static const uint8_t SND_VOL[4] = {0, 40, 68, 95};

// The level a cue plays at right now, or 0 when it must stay silent.
static uint8_t sound_level(void) {
#ifdef CAIRN_MUTE
  // Emulator builds (CAIRN_MUTE=1 pebble build): QEMU has no speaker and the
  // app exits on the first note, which since Sound defaults to Soft would mean
  // it exits the moment it opens. Nothing else changes.
  (void)SND_VOL;
  return 0;
#else
  // Quiet Time is the watch saying "not now". A breathing coach is exactly the
  // kind of app someone opens in a quiet room, so the cues go haptic-only for
  // the duration without touching the Sound setting.
  if (quiet_time_is_active()) return 0;
  // Muted system-wide (Settings → Sounds & Haptics): the firmware would drop
  // the notes anyway; don't hand it any.
  if (speaker_is_muted()) return 0;
  return SND_VOL[g_set.sound_vol & 3];
#endif
}

// ---------------------------------------------------------------------------
// The player: one stream of samples at a time, made by the synthesizer in
// music.c. The firmware buffers a quarter of a second of it and keeps another
// eighth in hand, which is what a busy moment on screen may take at most.
//
// On a Time 2 every sound ends in a faint tick, when the firmware cuts the
// amplifier's power. So a session is a single stream from beginning to end,
// silences included.
// ---------------------------------------------------------------------------
typedef struct { uint16_t at; uint8_t midi, velocity; uint16_t ring; } Tone;

#define PUMP_MS     30
#define EAGER_MS    5           // at first, until the firmware has all it can hold
#define BLOCKS      8           // rendered at a time
#define RETRY_MS    500
#define FADE_MS     160         // a little more than synth_fade() takes
#define LEAD_MS     800         // more than the firmware can have in hand
#define REST_MS     1000        // silence at the end, for a next sound to follow

typedef struct {
  Synth synth;
  int16_t out[BLOCKS * SYNTH_BLOCK];
  uint32_t len, pos;            // bytes in out, and how many the speaker has taken
  uint8_t level;
  bool is_music;
  bool closing;                 // fading out
  uint32_t at, end;             // ms rendered, and when to stop; a cue's, or the fade's
  Music music;
  const Tone *tones;
  int count, next;
  uint8_t bowl;                 // velocity
  uint16_t rings, again;
} Player;

static Player *s_player;
#ifndef CAIRN_MUTE
static AppTimer *s_pump_timer;
#endif

// Stops whatever sounds, at once.
static void hush(void) {
#ifndef CAIRN_MUTE
  if (s_pump_timer) app_timer_cancel(s_pump_timer);
  s_pump_timer = NULL;
  free(s_player);
  s_player = NULL;
  if (speaker_get_status() != SpeakerStatusIdle) speaker_stop();
#endif
}

#ifndef CAIRN_MUTE
#define BOWL_NOTE 69
static void strike(Player *p) {
  if (p->synth.strike) {
    synth_bowl(&p->synth, p->bowl, p->rings);
    return;
  }
  // No memory for the real one.
  synth_ring(&p->synth, BOWL_NOTE, p->bowl * 3 / 4, p->rings * 3 / 4);
  synth_ring(&p->synth, BOWL_NOTE + 17, p->bowl / 4, 700);
}

static void render(Player *p) {
  for (int i = 0; i < BLOCKS; i++, p->at += SYNTH_BLOCK * 1000 / SYNTH_RATE) {
    int16_t *out = p->out + i * SYNTH_BLOCK;
    if (!p->is_music && p->at + FADE_MS >= p->end) synth_fade(&p->synth, true);
    if (p->is_music) {
      music_render(&p->music, &p->synth, out);
      if (p->closing) synth_fade(&p->synth, true);
      continue;
    }
    if (p->bowl && (p->at == 0 || (p->again && p->at == p->again))) strike(p);
    while (p->next < p->count && p->tones[p->next].at <= p->at) {
      const Tone *t = &p->tones[p->next++];
      synth_ring(&p->synth, t->midi, t->velocity, t->ring);
    }
    synth_render(&p->synth, 0, 0, out);
  }
  p->pos = 0;
  p->len = sizeof(p->out);
}

// Hands the speaker what it can take, then comes back for more.
static void pump(void *context) {
  s_pump_timer = NULL;
  Player *p = s_player;
  if (!p) return;
  if (speaker_get_status() == SpeakerStatusIdle) {   // something more urgent took the speaker
    free(p);
    s_player = NULL;
    return;
  }
  while (true) {
    if (p->pos == p->len) {
      if (p->end && p->at >= p->end) {
        speaker_stream_close();                      // what it has still plays
        free(p);
        s_player = NULL;
        return;
      }
      render(p);
    }
    uint32_t want = p->len - p->pos;
    uint32_t took = speaker_stream_write((const uint8_t *)p->out + p->pos, want);
    p->pos += took;
    if (took < want) break;
  }
  s_pump_timer = app_timer_register(p->at < 450 ? EAGER_MS : PUMP_MS, pump, NULL);
}
#endif

// A player with the speaker open, or NULL when there must be no sound. Fill it
// in and call pump().
static Player *open_player(const int8_t *bowl) {
#ifdef CAIRN_MUTE
  return NULL;
#else
  uint8_t level = sound_level();
  if (!level) return NULL;
  hush();
  s_player = malloc(sizeof(Player));
  if (!s_player) return NULL;
  memset(s_player, 0, sizeof(Player));
  synth_init(&s_player->synth, bowl);
  s_player->level = level;
  if (!speaker_stream_open(SpeakerPcmFormat_16kHz_16bit, level)) {
    free(s_player);
    s_player = NULL;
  }
  return s_player;
#endif
}

static void start(void) {
#ifndef CAIRN_MUTE
  pump(NULL);
#endif
}

// ---------------------------------------------------------------------------
// Vibrations
// ---------------------------------------------------------------------------

// Phase haptics differ per phase so the pattern is recognizable eyes-closed:
// a short tap to breathe in, two light ticks to hold, a long pull to breathe
// out. In and out are kept far apart in length -- 60 ms against 140 ms was too
// close to tell apart on the wrist.
static void vibe(const uint32_t *segments, uint32_t count) {
  if (!g_set.haptics_on) return;
  VibePattern pat = {.durations = segments, .num_segments = count};
  vibes_enqueue_custom_pattern(pat);
}

static const uint32_t VIB_IN[]   = {45};
static const uint32_t VIB_HOLD[] = {25, 110, 25};
static const uint32_t VIB_OUT[]  = {300};
// In, then out: what turning Vibration on in Settings plays.
static const uint32_t VIB_SAMPLE[] = {45, 700, 300};
static const uint32_t VIB_DONE[] = {90, 120, 90, 120, 220};

void cue_phase_in(void)     { vibe(VIB_IN, SFX_N(VIB_IN)); }
void cue_phase_hold(void)   { vibe(VIB_HOLD, SFX_N(VIB_HOLD)); }
void cue_phase_out(void)    { vibe(VIB_OUT, SFX_N(VIB_OUT)); }
void cue_phase_sample(void) { vibe(VIB_SAMPLE, SFX_N(VIB_SAMPLE)); }
void cue_session_done(void) { vibe(VIB_DONE, SFX_N(VIB_DONE)); }

// ---------------------------------------------------------------------------
// The breath sounds of a session
// ---------------------------------------------------------------------------
static Music s_session;
static bool s_in_session;
static uint32_t s_retry_at;       // refused: not again before then

void sfx_music_start(const uint32_t phase_ms[4], uint32_t total_ms) {
  s_in_session = g_set.breath_sound != BREATH_OFF;
  if (!s_in_session) return;
  s_session = (Music){.kind = g_set.breath_sound, .last_note = total_ms > 1500 ? total_ms - 1500 : 0, .total = total_ms};
  memcpy(s_session.phase_ms, phase_ms, sizeof(s_session.phase_ms));
  s_retry_at = 0;
}

void sfx_music_poll(uint32_t elapsed) {
  if (!s_in_session) return;
  uint8_t level = sound_level();
  Player *p = s_player;
  if (p && p->is_music && !p->closing) {
    if (!level) {
      sfx_music_stop();
      return;
    }
    if (level != p->level) speaker_set_volume(p->level = level);
    // The picture and the sound run on their own clocks. Only when the sound
    // ran dry, or the picture stood still, are they put side by side again.
    if (p->music.at < elapsed || p->music.at > elapsed + LEAD_MS) music_seek(&p->music, &p->synth, elapsed);
    return;
  }
  if (!level || elapsed < s_retry_at || elapsed >= s_session.last_note) return;
  p = open_player(NULL);
  if (!p) {
    s_retry_at = elapsed + RETRY_MS;
    return;
  }
  p->is_music = true;
  p->music = s_session;
  music_seek(&p->music, &p->synth, elapsed);
  start();
}

// Fades out, over what the speaker still has in hand and a little more.
void sfx_music_stop(void) {
  Player *p = s_player;
  if (!p || !p->is_music || p->closing) return;
  p->closing = true;
  p->end = p->at + REST_MS;
}

void sfx_music_end(void) {
  if (!s_in_session) return;
  sfx_music_stop();
  s_in_session = false;
}

void cue_music_sample(void) {
  if (sound_level()) hush();      // the previous choice may still be playing
  if (g_set.breath_sound == BREATH_OFF) return;
  Player *p = open_player(NULL);
  if (!p) return;
  p->is_music = true;
  p->music = (Music){.kind = g_set.breath_sound, .phase_ms = {2200, 0, 2200, 0}, .last_note = 4300, .total = 6000};
  p->end = 6300;
  music_seek(&p->music, &p->synth, 0);
  start();
}

// ---------------------------------------------------------------------------
// The singing bowl: a strike and half a second of ring, which repeats while it
// dies away (tools/gen_sfx.py). Struck for the moments that frame a session --
// opening the app, the result, a badge, the daily reminder.
//
// 16 KB, loaded on first use and kept. That is more than the Pebble 2 Duo
// (flint) can spare, so there the same moments get ringing sine tones.
// ---------------------------------------------------------------------------
#define HEAP_MARGIN 9000

static int8_t *s_bowl;
static bool s_bowl_tried;

static bool bowl_ready(void) {
#if defined(PBL_COLOR)      // the 2 Duo does not carry the sample
  if (!s_bowl_tried) {
    s_bowl_tried = true;
    ResHandle h = resource_get_handle(RESOURCE_ID_SFX_BOWL);
    size_t size = resource_size(h);
    if (size == 2 * BOWL_BYTES && heap_bytes_free() >= size + HEAP_MARGIN) {
      s_bowl = malloc(size);
      if (s_bowl) resource_load(h, (uint8_t *)s_bowl, size);
    }
  }
#else
  s_bowl_tried = true;
#endif
  return s_bowl != NULL;
}

// Tones in the order they start, over `ms` in all. The array must stay around.
static void play(const Tone *tones, int count, uint32_t ms) {
  Player *p = open_player(NULL);
  if (!p) return;
  p->tones = tones;
  p->count = count;
  p->end = ms;
  start();
}

// The bowl struck at `velocity`, ringing for `ms`, and struck again after
// `again` ms if that is not 0; soft tones over it.
static void bowl(uint8_t velocity, uint16_t ms, uint16_t again, const Tone *tones, int count) {
  if (!sound_level()) return;
  hush();
  Player *p = open_player(bowl_ready() ? s_bowl : NULL);
  if (!p) return;
  p->tones = tones;
  p->count = count;
  p->end = ms + again + 1000;
  p->bowl = velocity;
  p->rings = ms;
  p->again = again;
  start();
}

// Opening: one soft strike. No vibration -- the watch was just woken by hand.
void cue_app_open(void) {
  static const Tone T[] = {{260, 81, 16, 1300}};
  bowl(62, 2500, 0, T, SFX_N(T));
}

// A finished session: a full strike left to ring out, with a slow chord of open
// fifths climbing out of it.
void cue_result_chime(void) {
  static const Tone T[] = {{240, 76, 34, 2200}, {620, 81, 30, 2400}, {1050, 88, 24, 2400}, {1550, 93, 14, 2200}};
  bowl(84, 5000, 0, T, SFX_N(T));
}

// A badge: the same bowl with a quick run of sparks over it.
void cue_badge(void) {
  static const Tone T[] = {{90, 81, 40, 500}, {200, 86, 40, 500}, {310, 88, 40, 600}, {430, 93, 38, 1600}};
  if (g_set.haptics_on) vibes_double_pulse();
  bowl(74, 3500, 0, T, SFX_N(T));
}

// The reminder always vibrates -- that is the reminder -- whatever the phase
// vibration setting says; the bowl follows Sound as every cue does.
void cue_reminder(void) {
  static const uint32_t VIB_REMIND[] = {120, 220, 120};
  VibePattern pat = {.durations = VIB_REMIND, .num_segments = SFX_N(VIB_REMIND)};
  vibes_enqueue_custom_pattern(pat);
  bowl(80, 4000, 1500, NULL, 0);
}

// ---------------------------------------------------------------------------
// Small cues: one or two short bells.
// ---------------------------------------------------------------------------

// Short and unmistakable: this is also the sample the Sound row plays, so it
// has to be obvious which level you just picked.
void cue_sample(void) {
  static const Tone T[] = {{0, 76, 60, 420}, {110, 81, 62, 700}};
  play(T, 2, 1300);
}

void cue_confirm(void) {
  if (g_set.haptics_on) vibes_short_pulse();
  cue_sample();
}

void cue_deny(void) {
  static const Tone T[] = {{0, 74, 56, 320}, {130, 69, 56, 560}};
  if (g_set.haptics_on) vibes_double_pulse();
  play(T, 2, 1300);
}
