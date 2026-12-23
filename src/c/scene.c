#include "scene.h"

#if defined(PBL_COLOR)
#include "stones.h"

#define W PBL_DISPLAY_WIDTH
#define H PBL_DISPLAY_HEIGHT
#define STRIDE (W / 2)
#define STONE_SINK 3         // px a stone rests into the one below it
#define MOON_X PBL_IF_ROUND_ELSE(W / 4 - 6, 27)
#define MOON_Y PBL_IF_ROUND_ELSE(76, 62)
#define SIN(a) sin_lookup((int32_t)(a) & 0xFFFF)
#define MS_TURN(ms, period) ((int32_t)((uint64_t)(ms) * TRIG_MAX_ANGLE / (period) & 0xFFFF))

static const uint8_t PAL[P_COUNT] = SCENE_PALETTE;
static const uint8_t BAYER[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};

static uint8_t *s_pic;       // the still picture, 4 bits a pixel
static uint8_t *s_stones;    // stones.raw
static SceneSpec s_spec;
static bool s_painted;

// ---------------------------------------------------------------------------
// The still picture
// ---------------------------------------------------------------------------

static void put(int x, int y, uint8_t c) {
  if (x < 0 || x >= W || y < 0 || y >= H) return;
  uint8_t *p = &s_pic[y * STRIDE + x / 2];
  *p = (x & 1) ? (*p & 0xF0) | c : (*p & 0x0F) | c << 4;
}

static uint8_t pic_at(int x, int y) {
  uint8_t v = s_pic[y * STRIDE + x / 2];
  return (x & 1) ? v & 15 : v >> 4;
}

static uint8_t stone_px(const Stone *st, int x, int y) {
  uint8_t v = s_stones[st->at + y * ((st->w + 1) / 2) + x / 2];
  return (x & 1) ? v & 15 : v >> 4;
}

static uint8_t gild(uint8_t c) {
  switch (c) {
    case P_WHITE: case P_PALE: case P_LILAC:                  return P_WHITE;
    case P_GREY:  case P_SAND: case P_DUSK: case P_ROSE:      return P_GOLD;
    case P_DARK:  case P_OLIVE: case P_PINE: case P_NAVY:     return P_SAND;
    default:                                                  return c;
  }
}

// A ridge line: three waves of different length, in px above its base.
static int ridge(int x, int seed, int height) {
  int32_t v = SIN(x * 260 + seed * 9000) * 5 + SIN(x * 710 + seed * 21000) * 3 +
              SIN(x * 1730 + seed * 5000);
  return height + v * height / 14 / TRIG_MAX_RATIO;
}

static void paint_sky(const SceneSpec *sp) {
  static const uint8_t SKY[4] = {P_NIGHT, P_NAVY, P_NAVY, P_COBALT};
  for (int x = 0; x < W; x++) {
    int far_y = sp->shore - ridge(x, 1, 44), near_y = sp->shore - ridge(x, 4, 25);
    for (int y = 0; y < sp->shore; y++) {
      uint8_t c;
      bool odd = (x ^ y) & 1;
      if (y >= near_y) {
        c = y < near_y + 5 ? P_PINE : (y < near_y + 11 && odd) ? P_PINE : P_NAVY;
      } else if (y >= far_y) {
        c = y < far_y + 2 ? P_DUSK : (y < far_y + 7 && odd) ? P_DUSK : P_COBALT;
      } else {
        // Black overhead, navy lower down, a last glow of cobalt on the horizon.
        int t = y * 48 / sp->shore;
        c = SKY[t / 16 + (t % 16 > BAYER[y & 3][x & 3])];
      }
      put(x, y, c);
    }
  }
}

static void paint_moon(void) {
  const int r = 11, haze = 6;
  for (int y = -r - haze; y <= r + haze; y++) {
    for (int x = -r - haze; x <= r + haze; x++) {
      int d = x * x + y * y;
      if (d <= r * r) {
        uint8_t c = P_PALE;
        if ((x - 3) * (x - 3) + (y + 3) * (y + 3) <= 9 || (x + 4) * (x + 4) + (y - 3) * (y - 3) <= 5 ||
            (x - 4) * (x - 4) + (y - 6) * (y - 6) <= 3) c = P_SAND;
        else if ((x + 3) * (x + 3) + (y + 3) * (y + 3) <= r * r / 3) c = P_WHITE;
        put(MOON_X + x, MOON_Y + y, c);
      } else {
        // A thinning ring of haze.
        int out = (d - r * r) * 16 / ((r + haze) * (r + haze) - r * r);
        if (out < 13 - BAYER[(MOON_Y + y) & 3][(MOON_X + x) & 3]) put(MOON_X + x, MOON_Y + y, P_COBALT);
      }
    }
  }
}

static void paint_beach(int shore) {
  for (int x = 0; x < W; x++) {
    int top = shore + 1 + (SIN(x * 900) + SIN(x * 370 + 9000)) / 40000;
    for (int y = top; y < H; y++) {
      int t = (y - shore) * 16 / 14;
      put(x, y, y == top ? P_PALE : t > BAYER[y & 3][x & 3] + 6 ? P_OLIVE : P_SAND);
    }
  }
  // Pebbles washed up around the cairn.
  for (int i = 0; i < 22; i++) {
    int x = (i * 73 + 11) % W, y = shore + 3 + (i * 37) % (H - shore > 8 ? H - shore - 4 : 4);
    int r = 1 + (i * 5) % 3;
    for (int dx = -r - 1; dx <= r + 1; dx++) {
      put(x + dx, y, dx < 0 ? P_GREY : P_DARK);
      put(x + dx, y + 1, P_DARK);
      put(x + dx, y + 2, P_NIGHT);
      if (dx > -r && dx < r) put(x + dx, y - 1, i % 3 ? P_WHITE : P_LILAC);
    }
  }
}

static void paint(const SceneSpec *sp) {
  s_spec = *sp;
  s_painted = true;
  memset(s_pic, P_NIGHT * 0x11, STRIDE * H);
  paint_sky(sp);
  if (sp->moon) paint_moon();
  if (sp->beach) paint_beach(sp->shore);
  int bottom = sp->shore + 3;
  for (int i = 0; i < sp->stones && i < NUM_STONES; i++) {
    const Stone *st = &STONES[i];
    int x0 = sp->cx - st->w / 2 + st->lean, y0 = bottom - st->h;
    bool gilded = sp->glow && i == sp->stones - 1;
    for (int y = 0; y < st->h; y++) {
      for (int x = 0; x < st->w; x++) {
        uint8_t c = stone_px(st, x, y);
        if (c != P_CLEAR) put(x0 + x, y0 + y, gilded ? gild(c) : c);
      }
    }
    bottom -= st->h - STONE_SINK;
  }
}

bool scene_open(void) {
  if (!s_stones) {
    s_stones = malloc(STONES_BYTES);
    if (s_stones) resource_load(resource_get_handle(RESOURCE_ID_STONES), s_stones, STONES_BYTES);
  }
  if (!s_pic) {
    s_pic = malloc(STRIDE * H);
    s_painted = false;
  }
  return s_pic && s_stones;
}

void scene_close(void) {
  free(s_pic);
  free(s_stones);
  s_pic = s_stones = NULL;
}

static bool ready(const SceneSpec *sp) {
  if (!scene_open()) return false;
  if (!s_painted || sp->shore != s_spec.shore || sp->cx != s_spec.cx || sp->stones != s_spec.stones ||
      sp->glow != s_spec.glow || sp->moon != s_spec.moon || sp->beach != s_spec.beach) paint(sp);
  return true;
}

// ---------------------------------------------------------------------------
// Colours under water. One row per depth band, one entry per palette colour;
// the bands are dithered into each other.
// ---------------------------------------------------------------------------
#define C(rgb) (0xC0 | ((rgb) >> 22 & 3) << 4 | ((rgb) >> 14 & 3) << 2 | ((rgb) >> 6 & 3))
#define BANDS 5
static const uint8_t WET[BANDS][P_COUNT] = {
  // CLEAR, NIGHT, NAVY, COBALT, PINE, DUSK, WHITE, GREY,
  // DARK, SAND, PALE, OLIVE, ROSE, MOSS, LILAC, GOLD
  // sunlit
  {C(0x00AAAA), C(0x00AAAA), C(0x00AAAA), C(0x00AAAA), C(0x00AAAA), C(0x00AAAA), C(0xFFFFFF), C(0xAAFFFF),
   C(0x005555), C(0x55AAAA), C(0xAAFFFF), C(0x005555), C(0x55AAAA), C(0x00AA55), C(0xAAFFFF), C(0xFFFFAA)},
  // shallow
  {C(0x0055AA), C(0x005555), C(0x0055AA), C(0x0055AA), C(0x005555), C(0x0055AA), C(0xAAFFFF), C(0x55AAAA),
   C(0x005555), C(0x55AA55), C(0x55FFAA), C(0x005555), C(0x555555), C(0x00AA55), C(0x55AAFF), C(0xAAFF55)},
  // deep
  {C(0x005555), C(0x000055), C(0x005555), C(0x005555), C(0x005555), C(0x005555), C(0x55AAAA), C(0x55AAAA),
   C(0x005555), C(0x55AA55), C(0x55AAAA), C(0x005555), C(0x555555), C(0x00AA55), C(0x55AAAA), C(0xAAAA55)},
  // abyss
  {C(0x000055), C(0x000000), C(0x000055), C(0x000055), C(0x000055), C(0x000055), C(0x55AAAA), C(0x005555),
   C(0x000055), C(0x005555), C(0x55AAAA), C(0x000055), C(0x000055), C(0x005555), C(0x0055AA), C(0x55AA55)},
  // bottomless: nothing left, for the text on Home
  {C(0x000055), C(0x000055), C(0x000055), C(0x000055), C(0x000055), C(0x000055), C(0x000055), C(0x000055),
   C(0x000055), C(0x000055), C(0x000055), C(0x000055), C(0x000055), C(0x000055), C(0x000055), C(0x000055)},
};
#define FOAM C(0xAAFFFF)

// ---------------------------------------------------------------------------
// A frame
// ---------------------------------------------------------------------------
typedef struct {
  GBitmap *fb;
  uint8_t *row;
  int x0, x1;       // the row's visible columns, inclusive
} Frame;

static void frame_row(Frame *f, int y) {
  GBitmapDataRowInfo r = gbitmap_get_data_row_info(f->fb, y);
  f->row = r.data;
  f->x0 = r.min_x < 0 ? 0 : r.min_x;
  f->x1 = r.max_x >= W ? W - 1 : r.max_x;
}

static void fb_run(Frame *f, int x, int y, int w, uint8_t c) {
  if (y < 0 || y >= H) return;
  frame_row(f, y);
  int e = x + w - 1;
  if (x < f->x0) x = f->x0;
  if (e > f->x1) e = f->x1;
  if (e >= x) memset(f->row + x, c, e - x + 1);
}

static void fb_px(Frame *f, int x, int y, uint8_t c) { fb_run(f, x, y, 1, c); }

static void dry_row(Frame *f, int y) {
  frame_row(f, y);
  const uint8_t *src = &s_pic[y * STRIDE];
  uint8_t *d = f->row;
  int x = f->x0;
  if (x & 1) { d[x] = PAL[src[x / 2] & 15]; x++; }
  for (; x < f->x1; x += 2) {
    uint8_t v = src[x / 2];
    d[x] = PAL[v >> 4];
    d[x + 1] = PAL[v & 15];
  }
  if (x == f->x1) d[x] = PAL[src[x / 2] >> 4];
}

// The picture's row `from` seen through water of `depth` (1/16 bands), shifted
// `shift` px, into screen row y.
static void wet_row(Frame *f, int y, int from, int shift, int depth) {
  frame_row(f, y);
  int band = depth / 16, part = depth % 16;
  if (band >= BANDS - 1) { band = BANDS - 2; part = 16; }
  const uint8_t *lut[4];
  for (int i = 0; i < 4; i++) lut[i] = WET[band + (part > BAYER[y & 3][i])];
  const uint8_t *src = &s_pic[from * STRIDE];
  uint8_t *d = f->row;
  for (int x = f->x0; x <= f->x1; x++) {
    // The shifted ends would read outside the row: hold the edge pixel there.
    int s = x + shift;
    if (s < 0) s = 0;
    else if (s >= W) s = W - 1;
    uint8_t v = src[s >> 1];
    d[x] = lut[x & 3][(s & 1) ? v & 15 : v >> 4];
  }
}

static void draw_stars(Frame *f, uint32_t ms, int lowest, int cx) {
  if (lowest < 14) return;
  for (int i = 0; i < 40; i++) {
    int x = (i * 83 + 17) % W, y = 6 + (i * 47) % (lowest - 8);
    // None among the words, where one reads as a stray comma.
    if (y < cx - 8 && x > cx - 52 && x < cx + 64) continue;
    // Only where the night is really open: not on the moon or the hills.
    uint8_t v = pic_at(x, y);
    if (v != P_NIGHT && v != P_NAVY) continue;
    int t = (int)((ms / 90 + i * 37) % 64);
    fb_px(f, x, y, t < 3 ? C(0xFFFFFF) : t < 8 ? C(0xAAAAFF) : (i % 3) ? C(0x555555) : C(0xAAAAAA));
    if (t < 3 && i % 4 == 0) {
      fb_px(f, x - 1, y, C(0x5555AA));
      fb_px(f, x + 1, y, C(0x5555AA));
      fb_px(f, x, y - 1, C(0x5555AA));
      fb_px(f, x, y + 1, C(0x5555AA));
    }
  }
}

// ---------------------------------------------------------------------------
// The session's tide
// ---------------------------------------------------------------------------
#define AMP_A (5 * 256)
#define AMP_B (3 * 256)

// The surface at column x, 1/256 px. Everything is summed before it is rounded
// to a pixel, so each column steps at its own moment and a slow tide creeps
// instead of ticking down a row at a time.
static int32_t wave_at(int32_t surface, int32_t a, int32_t b, int x) {
  return surface + SIN(a + x * (TRIG_MAX_ANGLE / 94)) * AMP_A / TRIG_MAX_RATIO +
         SIN(x * (TRIG_MAX_ANGLE / 43) - b) * AMP_B / TRIG_MAX_RATIO;
}

static int wobble(int y, uint32_t ms, int depth) {
  int32_t amp = (depth > 40 ? 40 : depth) + 14;       // calmer at the surface
  return SIN(y * 2900 + MS_TURN(ms, 2600)) * amp / 27 / TRIG_MAX_RATIO;
}

void scene_draw_tide(GContext *ctx, const SceneSpec *sp, int32_t surface, uint32_t ms) {
  if (!ready(sp)) return;
  Frame f = {.fb = graphics_capture_frame_buffer(ctx)};
  if (!f.fb) return;

  int32_t a = MS_TURN(ms, 3600), b = MS_TURN(ms, 2400);
  static int16_t crest[W];
  int top = H, flat = 0;
  for (int x = 0; x < W; x += 2) {
    int y = wave_at(surface, a, b, x) >> 8;
    crest[x] = crest[x + 1] = (int16_t)y;
    if (y < top) top = y;
    if (y > flat) flat = y;
  }
  if (top < 0) top = 0;
  if (flat > H) flat = H;

  int level = surface >> 8;
  for (int y = 0; y < H; y++) {
    if (y >= flat) {
      int d = y - level;
      int depth = d < 14 ? 0 : (d - 14) * 16 / 22;
      wet_row(&f, y, y, wobble(y, ms, d), depth > 48 ? 48 : depth);
      continue;
    }
    dry_row(&f, y);
    if (y < top) continue;
    for (int x = f.x0; x <= f.x1; x++) {
      if (y >= crest[x]) f.row[x] = WET[0][pic_at(x, y)];
    }
  }
  draw_stars(&f, ms, top < sp->shore ? top : sp->shore, sp->cx);

  // Slivers of light under the surface, the nearer the brighter, drifting two
  // ways.
  for (int i = 0; i < 20; i++) {
    int d = 5 + (i * 29) % 64, y = level + 8 + d;
    if (y >= sp->shore) continue;
    int drift = (int)(ms / (60 + d * 3) % (W + 20));
    int x = (i * 67 + ((i & 1) ? drift : W + 20 - drift)) % (W + 20) - 10;
    int w = 3 + (i * 5) % 7 + SIN(MS_TURN(ms + i * 700, 2300)) * 2 / TRIG_MAX_RATIO;
    fb_run(&f, x, y, w, d < 22 ? C(0x55FFFF) : d < 44 ? C(0x00AAAA) : C(0x0055AA));
    if (d < 22 && w > 4) fb_run(&f, x + 2, y + 1, w - 4, C(0x55FFFF));
  }

  // Bubbles from the sand.
  for (int i = 0; i < 7; i++) {
    int period = 5200 + i * 830, p = (int)((ms + i * 2311) % period);
    int y = sp->shore + 6 - p * 100 / period;
    int x = 14 + (i * 61) % (W - 28) + SIN(MS_TURN(p, 900)) * 2 / TRIG_MAX_RATIO;
    if (y < flat + 3 || y >= H - 2) continue;
    if (i & 1) {
      fb_px(&f, x, y, FOAM);
    } else {
      fb_px(&f, x, y - 1, FOAM);
      fb_px(&f, x - 1, y, FOAM);
      fb_px(&f, x + 1, y, C(0x55AAAA));
      fb_px(&f, x, y + 1, C(0x55AAAA));
    }
  }

  // The crest: a white line with foam behind it, closing the step to the
  // previous column.
  for (int x = 0; x < W; x += 2) {
    int y = crest[x], prev = crest[x ? x - 2 : 0];
    int y0 = y < prev ? y : prev, y1 = y < prev ? prev : y;
    fb_run(&f, x, y0 - 1, 2, C(0xFFFFFF));
    for (int k = y0; k <= y1; k++) fb_run(&f, x, k, 2, FOAM);
    if (x * 7 / 2 % 5 < 3) fb_run(&f, x, y1 + 1, 2, C(0x55FFFF));
  }
  graphics_release_frame_buffer(ctx, f.fb);
}

// ---------------------------------------------------------------------------
// Home's still water
// ---------------------------------------------------------------------------
#define LAND 5      // px of sand between the shore line and the water

void scene_draw_shore(GContext *ctx, const SceneSpec *sp, uint32_t ms) {
  if (!ready(sp)) return;
  Frame f = {.fb = graphics_capture_frame_buffer(ctx)};
  if (!f.fb) return;
  const int water = sp->shore + LAND;
  for (int y = 0; y < water + 2; y++) dry_row(&f, y);
  // The spit the cairn stands on: sand, crumbling into shadow at its ends.
  for (int y = sp->shore; y < water + 2; y++) {
    int k = y - sp->shore, half = W / 3 + 6;
    for (int x = sp->cx - half; x <= sp->cx + half; x++) {
      if (x < 0 || x >= W || pic_at(x, y) != P_NIGHT) continue;      // the bottom stone's foot
      int edge = half - (x > sp->cx ? x - sp->cx : sp->cx - x);
      if (edge < 16 && edge < BAYER[y & 3][x & 3]) continue;
      fb_px(&f, x, y, k == 0 ? C(0xFFFFAA) : k < 3 ? C(0xAAAA55) : C(0x555500));
    }
  }
  for (int y = water + 2; y < H; y++) {
    // Mirrored, squeezed a little, and stirred more the nearer it comes.
    int d = y - water, from = sp->shore - d * 5 / 4;
    if (from < 0) from = 0;
    int shift = SIN(y * 5200 - MS_TURN(ms, 3100)) * (d + 10) / 16 / TRIG_MAX_RATIO;
    // Fading fast: the pattern is written on it from about 20 px down.
    wet_row(&f, y, from, shift, 20 + d * 44 / 24);
  }
  draw_stars(&f, ms, sp->shore - 40, sp->cx);
  // The moon's road on the water, and stray glints beside it.
  for (int i = 0; i < 16; i++) {
    int y = water + 4 + i * 3, s = SIN(MS_TURN(ms + i * 470, 1900)) * 5 / TRIG_MAX_RATIO;
    if (sp->moon && s > -3) {
      fb_run(&f, MOON_X - 5 - s / 2 + (i * 7) % 5, y, 6 + s,
             i < 5 ? C(0xFFFFAA) : i < 10 ? C(0xAAAAAA) : C(0x5555AA));
    }
    if (s > 1) fb_run(&f, (i * 89 + 60) % W, y, 3 + s, i < 5 ? C(0x55AAAA) : C(0x0055AA));
  }
  // The water's edge, breathing in and out along the sand.
  for (int x = 0; x < W; x += 2) {
    int y = water + 1 + (SIN(MS_TURN(ms, 4200) + x * 420) * 3 / 2 + SIN(x * 1500 - MS_TURN(ms, 2700))) / TRIG_MAX_RATIO;
    fb_run(&f, x, y, 2, FOAM);
    if (x % 6 < 3) fb_run(&f, x, y + 1, 2, C(0x55AAAA));
  }
  graphics_release_frame_buffer(ctx, f.fb);
}

void scene_draw_stones(GContext *ctx, int16_t cx, int16_t base, int from, int to,
                       int16_t lift, bool glow) {
  if (!scene_open()) return;
  Frame f = {.fb = graphics_capture_frame_buffer(ctx)};
  if (!f.fb) return;
  int bottom = base;
  for (int i = from; i < to && i < NUM_STONES; i++) {
    const Stone *st = &STONES[i];
    bool top = i == to - 1;
    int x0 = cx - st->w / 2 + st->lean, y0 = bottom - st->h - (top ? lift : 0);
    for (int y = 0; y < st->h; y++) {
      if (y0 + y < 0 || y0 + y >= H) continue;
      frame_row(&f, y0 + y);
      for (int x = 0; x < st->w; x++) {
        uint8_t c = stone_px(st, x, y);
        if (c != P_CLEAR && x0 + x >= f.x0 && x0 + x <= f.x1) f.row[x0 + x] = PAL[(top && glow) ? gild(c) : c];
      }
    }
    bottom -= st->h - STONE_SINK;
  }
  graphics_release_frame_buffer(ctx, f.fb);
}
#endif
