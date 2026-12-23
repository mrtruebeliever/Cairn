#pragma once
#include <pebble.h>

// The moonlit shore, on the colour screens: sky, hills, beach, cairn and
// water, written straight into the frame buffer. The black-and-white Pebble 2
// Duo keeps the primitives in art.c.
//
// What stands still -- everything above the water -- is painted once into a
// picture of 4 bits a pixel. A frame then copies that picture row by row, and
// the water is the same picture looked up through another set of colours, so
// the drowned stones, the sand and the hills all show through it for free.

// Everything that decides the still picture. All positions are screen rows, not
// layer rows.
typedef struct {
  int16_t shore;     // where the cairn stands
  int16_t cx;        // its middle
  int8_t  stones;
  bool    glow;      // gild the top stone
  bool    moon;      // left out where text needs the sky
  bool    beach;     // sand below the shore (the session); water otherwise
} SceneSpec;

#if defined(PBL_COLOR)
// Reads the stones and claims the picture's memory; false when there is none,
// in which case nothing below draws. Safe to call again.
bool scene_open(void);
void scene_close(void);

// The session: water over the beach, its level at `surface` in 1/256 px.
// `ms` runs the waves, stars and bubbles.
void scene_draw_tide(GContext *ctx, const SceneSpec *spec, int32_t surface, uint32_t ms);

// Home: the cairn on the waterline with its reflection in front of it.
void scene_draw_shore(GContext *ctx, const SceneSpec *spec, uint32_t ms);

// Just stones, `from` up to but not including `to`, on a base at (cx, base) on
// the screen. The last one is lifted `lift` px and, with glow, gilded.
void scene_draw_stones(GContext *ctx, int16_t cx, int16_t base, int from, int to,
                       int16_t lift, bool glow);
#endif
