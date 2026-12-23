#include "result_window.h"
#include "touch_nav.h"
#include "art.h"
#include "backlight.h"
#include "home_window.h"
#include "i18n.h"
#include "scene.h"
#include "sfx.h"
#include "stats.h"
#include <string.h>

static Window *s_win;
static Layer *s_lay;
static SessionResult s_res;
static uint32_t s_fresh;
static int8_t s_badge_page;     // index into the fresh badges, -1 = summary
static GBitmap *s_badge_bmp;    // medal art for s_badge_page, NULL on the summary
static AppTimer *s_anim_timer;
static bool s_anim;             // the stone is on its way, or still shining
static bool s_landed;
static uint64_t s_anim_start;

static int next_fresh_badge(int from) {
  for (int b = from; b < NUM_BADGES; b++) {
    if (s_fresh & (1u << b)) return b;
  }
  return -1;
}

// The medal art, one 72x72 image per badge. Only the page on screen is held in
// memory: six at once is pointless when they are shown one after the other.
// Listed by name rather than RESOURCE_ID_IMG_BADGE_0 + badge, so a reordering of
// the resources in package.json cannot silently hand out the wrong medal.
static void badge_bitmap_load(int badge) {
  static const uint32_t ids[NUM_BADGES] = {
    RESOURCE_ID_IMG_BADGE_0, RESOURCE_ID_IMG_BADGE_1, RESOURCE_ID_IMG_BADGE_2,
    RESOURCE_ID_IMG_BADGE_3, RESOURCE_ID_IMG_BADGE_4, RESOURCE_ID_IMG_BADGE_5,
  };
  if (s_badge_bmp) {
    gbitmap_destroy(s_badge_bmp);
    s_badge_bmp = NULL;
  }
  if (badge >= 0 && badge < NUM_BADGES) s_badge_bmp = gbitmap_create_with_resource(ids[badge]);
}

// ---------------------------------------------------------------------------
// The new stone: it drops a beat after the summary appears, hops twice, throws
// up a little dust and shines for a moment. The bowl is struck as it lands.
// ---------------------------------------------------------------------------
#define FRAME_MS  33
#define WAIT_MS   450
#define FALL_MS   430
#define FALL_PX   96
#define DUST_MS   420
#define SHINE_MS  1500
// Hops after the landing: how long, how high.
static const struct { uint16_t ms; uint8_t px; } HOPS[] = {{190, 7}, {110, 2}};

static uint32_t anim_ms(void) {
  time_t s;
  uint16_t ms;
  time_ms(&s, &ms);
  uint64_t now = (uint64_t)s * 1000 + ms;
  if (!s_anim_start) s_anim_start = now;
  return (uint32_t)(now - s_anim_start);
}

// How far the new stone is above its place; -1 while it is still out of sight.
static int16_t stone_lift(uint32_t t) {
  if (!s_anim) return 0;
  if (t < WAIT_MS) return -1;
  t -= WAIT_MS;
  if (t < FALL_MS) return FALL_PX - (int16_t)(FALL_PX * (t * t / FALL_MS) / FALL_MS);
  t -= FALL_MS;
  for (unsigned i = 0; i < ARRAY_LENGTH(HOPS); i++) {
    if (t < HOPS[i].ms) return (int16_t)(4 * HOPS[i].px * t * (HOPS[i].ms - t) / (HOPS[i].ms * HOPS[i].ms));
    t -= HOPS[i].ms;
  }
  return 0;
}

static void anim_tick(void *data) {
  s_anim_timer = NULL;
  uint32_t t = anim_ms();
  if (!s_landed && t >= WAIT_MS + FALL_MS) {
    s_landed = true;
    // After a badge its own bowl is still ringing: leave it.
    if (!s_fresh) cue_result_chime();
  }
  s_anim = t < WAIT_MS + FALL_MS + SHINE_MS;
  if (s_anim) s_anim_timer = app_timer_register(FRAME_MS, anim_tick, NULL);
  layer_mark_dirty(s_lay);
}

static void start_anim(void) {
  s_anim = true;
  s_landed = false;
  s_anim_start = 0;
  anim_ms();
  if (!s_anim_timer) s_anim_timer = app_timer_register(FRAME_MS, anim_tick, NULL);
}

// The cairn with its newest stone, standing at (cx, base) in the layer. Only its
// top is shown when it is tall, so the newest stone is always the one that falls.
static void draw_growing_cairn(GContext *ctx, int16_t cx, int16_t base) {
  const int stones = stats_cairn_stones();
  const uint32_t t = anim_ms();
  const int16_t lift = stone_lift(t);
  const int32_t since = (int32_t)t - WAIT_MS - FALL_MS;      // the landing
  const bool shine = s_anim ? since >= 0 : g_stats.streak >= 7;
#if defined(PBL_COLOR)
  const int show = 4, from = stones > show ? stones - show : 0;
  GPoint at = layer_get_frame(s_lay).origin;
  graphics_context_set_fill_color(ctx, COL_SAND);
  graphics_fill_rect(ctx, GRect(cx - 38, base - 1, 76, 2), 0, GCornerNone);
  scene_draw_stones(ctx, at.x + cx, at.y + base + 1, from, lift < 0 ? stones - 1 : stones,
                    lift < 0 ? 0 : lift, shine && lift >= 0);
#else
  const int show = 3, n = stones > show ? show : stones;
  draw_cairn(ctx, GPoint(cx, base), (lift < 0 || since < 0) && s_anim ? n - 1 : n, 32, shine);
#endif
  if (!s_anim || since < 0 || since >= DUST_MS) return;
  // Dust, thrown out sideways and settling, from under the stone that landed.
  int16_t y = base - PBL_IF_COLOR_ELSE(stones > 3 ? 45 : stones * 14 - 10, 11 * (stones > 3 ? 2 : stones - 1));
  graphics_context_set_fill_color(ctx, since < DUST_MS / 2 ? COL_TEXT : COL_DIM);
  for (int i = 0; i < 8; i++) {
    int32_t out = 12 + since * (10 + i * 5 % 14) / DUST_MS, up = 4 * (3 + i % 3) * since * (DUST_MS - since) / (DUST_MS * DUST_MS);
    int16_t size = since < DUST_MS / 3 ? 2 : 1;
    graphics_fill_rect(ctx, GRect(cx + (i & 1 ? out : -out), y - (int16_t)up - i % 3, size, size), 0, GCornerNone);
  }
}

static void stop_anim(void) {
  if (s_anim_timer) {
    app_timer_cancel(s_anim_timer);
    s_anim_timer = NULL;
  }
}

// ---------------------------------------------------------------------------
// Drawing
// ---------------------------------------------------------------------------

static void draw_badge_page(GContext *ctx, GRect b, int badge) {
  GFont f14  = fonts_get_system_font(FONT_KEY_GOTHIC_14);
  GFont f24b = fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD);
  GFont f18b = fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD);

  draw_center(ctx, S(S_BADGE_NEW), f18b, BY_SIZE(16, 4), 24, b, COL_ACCENT);
  const int16_t medal_y = BY_SIZE(60, 30);   // top of the 72px medal
  if (s_badge_bmp) {
    // Same 72 px footprint the primitive medal had. GCompOpSet keeps the corners
    // around the round medal transparent so the night sky shows through.
    graphics_context_set_compositing_mode(ctx, GCompOpSet);
    graphics_draw_bitmap_in_rect(ctx, s_badge_bmp, GRect(b.size.w / 2 - 36, medal_y, 72, 72));
    graphics_context_set_compositing_mode(ctx, GCompOpAssign);
  } else {
    draw_badge(ctx, GPoint(b.size.w / 2, medal_y + 36), 36, badge, true);
  }
  draw_center(ctx, badge_name(badge), BY_SIZE(f24b, f18b), BY_SIZE(142, 104), 30, b, COL_TEXT);
  draw_center(ctx, badge_desc(badge), f14, BY_SIZE(172, 126), 18, b, COL_DIM);
  draw_center(ctx, S(S_HINT_CLOSE), f14, BY_SIZE(206, 148), 18, b, COL_DIM);
}

// Measures a string so the pieces of the duration/heart-rate row can be laid out
// left to right without guessing at character widths.
static int16_t text_w(const char *text, GFont font) {
  return graphics_text_layout_get_content_size(text, font, GRect(0, 0, 200, 40),
             GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft).w;
}

static void draw_summary(GContext *ctx, GRect b) {
  GFont f14  = fonts_get_system_font(FONT_KEY_GOTHIC_14);
  GFont f18  = fonts_get_system_font(FONT_KEY_GOTHIC_18);
  GFont f18b = fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD);
  GFont f24b = fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD);
  GFont f28b = fonts_get_system_font(FONT_KEY_GOTHIC_28_BOLD);

  char buf[48];

  // The heading spans the full width. It used to share the line with the cairn
  // column, which truncated "New best score!" to "New best sco..." for no reason
  // — nothing else is drawn up here.
  graphics_context_set_text_color(ctx, s_res.new_best ? COL_ACCENT : COL_TEXT);
  graphics_draw_text(ctx, s_res.new_best ? S(S_NEW_BEST) : S(S_RESULT_TITLE), f18b,
                     GRect(BY_SIZE(6, 3), BY_SIZE(2, -3), b.size.w - 12, 22),
                     GTextOverflowModeTrailingEllipsis, TITLE_ALIGN, NULL);

  graphics_context_set_text_color(ctx, COL_DIM);
  graphics_draw_text(ctx, S(S_RESULT_CALM), f14, GRect(BY_SIZE(6, 3), BY_SIZE(26, 18), 90, 16),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);

  snprintf(buf, sizeof(buf), "%d", (int)s_res.score);
  graphics_context_set_text_color(ctx, COL_ACCENT);
  graphics_draw_text(ctx, buf, BY_SIZE(f28b, f24b), GRect(BY_SIZE(6, 3), BY_SIZE(40, 30), 90, 36),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);

  // The cairn grows beside the score. The streak has no text line here: the stack
  // *is* the streak, and Home spells the number out a moment later.
  draw_growing_cairn(ctx, b.size.w - BY_SIZE(46, 26), BY_SIZE(84, 60));

  // Duration and the heart-rate delta share one full-width line at the larger
  // size. Without a reading the "no heart rate" note sits beside the duration
  // rather than below it, so the coaching line below keeps all four of its rows —
  // and that is exactly the case whose advice is the longest.
  // Compact: one size down, and the row moves up under the score.
  GFont frow = BY_SIZE(f24b, f18b);
  const int16_t row_y = BY_SIZE(86, 62);
  int16_t x = BY_SIZE(6, 3);
  snprintf(buf, sizeof(buf), "%d:%02d", s_res.dur_s / 60, s_res.dur_s % 60);
  int16_t w = text_w(buf, frow);
  graphics_context_set_text_color(ctx, COL_VALUE);
  graphics_draw_text(ctx, buf, frow, GRect(x, row_y, w + 4, 30),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
  x += w + BY_SIZE(14, 8);

  if (s_res.has_hr) {
    snprintf(buf, sizeof(buf), "%d", (int)s_res.hr_start);
    w = text_w(buf, frow);
    graphics_context_set_text_color(ctx, COL_HR);
    graphics_draw_text(ctx, buf, frow, GRect(x, row_y, w + 4, 30),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
    x += w + 6;
    draw_delta_arrow(ctx, GPoint(x + 7, row_y + BY_SIZE(15, 11)), COL_HR);
    x += 18;
    snprintf(buf, sizeof(buf), "%d bpm", (int)s_res.hr_end);
    graphics_draw_text(ctx, buf, frow, GRect(x, row_y, b.size.w - x - 6, 30),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
  } else if (HAS_HRM) {
    // A watch without a sensor has nothing to apologise for.
    graphics_context_set_text_color(ctx, COL_DIM);
    graphics_draw_text(ctx, S(S_RESULT_NO_HR), f18, GRect(x, row_y + BY_SIZE(6, 2), b.size.w - x - 6, 22),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
  }

  graphics_context_set_stroke_color(ctx, COL_SAND);
  graphics_draw_line(ctx, GPoint(6, BY_SIZE(118, 86)), GPoint(b.size.w - 6, BY_SIZE(118, 86)));

  // The one coaching line for this session: four rows of Gothic 18, which is
  // enough for the wordiest advice in every language.
  // Compact: Gothic 14 down to the bottom edge -- the close hint gives up its
  // row, SELECT and BACK both still close.
  draw_wrapped(ctx, S(insights_session_tip(&s_res)), BY_SIZE(f18, f14),
               BY_SIZE(GRect(6, 122, b.size.w - 12, 78), GRect(3, 88, b.size.w - 6, 80)),
               COL_TEXT);

#if !COMPACT
  draw_center(ctx, S(S_HINT_CLOSE), f14, 202, 20, b, COL_DIM);
#endif
}

static void result_update(Layer *layer, GContext *ctx) {
  GRect b = layer_get_bounds(layer);
  graphics_context_set_fill_color(ctx, COL_BG);
  graphics_fill_rect(ctx, b, 0, GCornerNone);

  if (s_badge_page >= 0) draw_badge_page(ctx, b, s_badge_page);
  else draw_summary(ctx, b);
}

// ---------------------------------------------------------------------------
// Input & lifecycle
// ---------------------------------------------------------------------------

static void res_select(ClickRecognizerRef rec, void *ctx) {
  backlight_touch();
  if (s_badge_page >= 0) {
    int next = next_fresh_badge(s_badge_page + 1);
    s_badge_page = (int8_t)next;
    badge_bitmap_load(next);
    if (next >= 0) cue_badge();
    else start_anim();
    layer_mark_dirty(s_lay);
    return;
  }
  window_stack_pop(true);
}

// --- Touch: tap advances the badge pages / dismisses, swipe right goes back ---

bool result_window_is_top(void) {
  return s_win && window_stack_get_top_window() == s_win;
}

void result_window_handle_touch(const TouchEvent *event) {
  switch (touch_nav_feed(NULL, event, NULL)) {
    case TOUCH_NAV_TAP:  res_select(NULL, NULL); break;
    case TOUCH_NAV_BACK: window_stack_pop(true); break;
    default: break;
  }
}

static void res_clicks(void *context) {
  window_single_click_subscribe(BUTTON_ID_SELECT, res_select);
}

static void res_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  badge_bitmap_load(s_badge_page);
  s_lay = layer_create(panel_frame(root));
  layer_set_update_proc(s_lay, result_update);
  layer_add_child(root, s_lay);
}

static void res_unload(Window *window) {
  stop_anim();
  s_anim = false;
  badge_bitmap_load(-1);
  layer_destroy(s_lay);
  s_lay = NULL;
  window_destroy(s_win);
  s_win = NULL;
  home_window_refresh();
}

static void res_appear(Window *window) {
  backlight_apply();
  // On the summary the bowl waits for the stone to land.
  if (s_badge_page >= 0) cue_badge();
  else start_anim();
}

void result_window_push(const SessionResult *res, uint32_t fresh_badges) {
  s_res = *res;
  s_fresh = fresh_badges;
  s_badge_page = (int8_t)next_fresh_badge(0);

  s_win = window_create();
  window_set_background_color(s_win, COL_BG);
  window_set_click_config_provider(s_win, res_clicks);
  window_set_touch_bridge_disabled(s_win, true);
  window_set_window_handlers(s_win, (WindowHandlers){
    .load = res_load, .unload = res_unload, .appear = res_appear,
  });
  // No slide: see session_window_push.
  window_stack_push(s_win, false);
}
