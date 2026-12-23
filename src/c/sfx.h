#pragma once
#include "config.h"

// Everything Cairn plays or vibrates. Every call is gated by the Sound /
// Vibration settings, so Sound=Off runs completely silent (which is also what
// keeps the emulator alive -- QEMU has no speaker and any playback exits the
// app).

// A singing-bowl strike when the app opens. Silent unless Sound is on.
void cue_app_open(void);

// The daily breathing reminder: a vibration and two bowl strikes.
void cue_reminder(void);

// A phase change: the vibration that tells which phase it is.
void cue_phase_in(void);
void cue_phase_hold(void);
void cue_phase_out(void);

// The breath sounds of a session, short or flowing, behind Breath sound (off by
// default) as well as Sound. Start claims its memory, poll keeps it going and is called every
// frame with the time breathed so far, stop silences it at once; polling again
// after a stop picks it up from there.
void sfx_music_start(const uint32_t phase_ms[4], uint32_t total_ms);
void sfx_music_poll(uint32_t elapsed_ms);
void sfx_music_stop(void);
void sfx_music_end(void);

// Vibration marking the end of a session. The matching chime is
// cue_result_chime(), played by the result screen as the new stone lands.
void cue_session_done(void);
void cue_result_chime(void);
void cue_badge(void);
void cue_confirm(void);
void cue_deny(void);

// A sample blip at the current volume, for the Sound row in Settings.
void cue_sample(void);

// One quick breath of the chosen breath sound, for its row in Settings. Silent
// when that is Off.
void cue_music_sample(void);

// The inhale and exhale vibrations back to back, for the Vibration row.
void cue_phase_sample(void);
