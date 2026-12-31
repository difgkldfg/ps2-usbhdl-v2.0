#include <dmaKit.h>
#include <gsKit.h>
#include <kernel.h>
#include <malloc.h>
#include <stdint.h>
#include <string.h>

#include "ui_font.h"
#include "ui_gfx.h"

/* ===========================================================
 * Internal state & helpers
 * =========================================================== */

static GSGLOBAL *gs = NULL;
static GSTEXTURE tex_font;
static GSTEXTURE tex_atlas;
static GSTEXTURE tex_glow;
static int gfx_ready = 0;

/* Font texture layout: 16 cols x 6 rows of 16x16 cells = 256x128. */
#define FONT_TEX_W 256
#define FONT_TEX_H 128
#define FONT_CELL 16
#define FONT_COLS 16

/* Procedural atlas: 4x4 grid of 32x32 tiles = 128x128 (fits all icons).
 * Corner circle texture is stored separately in tex_glow (64x64). */
#define ATLAS_TILE 32
#define ATLAS_COLS 4
#define ATLAS_TEX_W 128
#define ATLAS_TEX_H 128

#define GLOW_TEX_SIZE 64

static inline uint32_t pack_tex_px(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
  return (uint32_t)r | ((uint32_t)g << 8) | ((uint32_t)b << 16) |
         ((uint32_t)a << 24);
}

static inline uint64_t gs_col(gfx_col_t c) {
  return GS_SETREG_RGBAQ(c.r, c.g, c.b, c.a, 0x00);
}

/* Texture modulation in PS2 GS uses 0x80 as 1.0x for RGB as well as A. */
static inline uint64_t gs_tint(gfx_col_t c) {
  uint8_t r = (uint8_t)(((unsigned)c.r * 128U + 127U) / 255U);
  uint8_t g = (uint8_t)(((unsigned)c.g * 128U + 127U) / 255U);
  uint8_t b = (uint8_t)(((unsigned)c.b * 128U + 127U) / 255U);
  return GS_SETREG_RGBAQ(r, g, b, c.a, 0x00);
}

static inline float fclamp01(float v) {
  if (v < 0.0f)
    return 0.0f;
  if (v > 1.0f)
    return 1.0f;
  return v;
}

static inline float fabs_f(float v) { return v < 0.0f ? -v : v; }

static inline float fmin_f(float a, float b) { return a < b ? a : b; }
static inline float fmax_f(float a, float b) { return a > b ? a : b; }

static float fast_sqrt(float x) {
  if (x <= 0.0f)
    return 0.0f;
  float g = x > 1.0f ? x * 0.5f : 1.0f;
  int i;
  for (i = 0; i < 6; i++)
    g = 0.5f * (g + x / g);
  return g;
}

/* Signed distance from point (px, py) to segment (ax, ay)-(bx, by). */
static float dist_to_seg(float px, float py, float ax, float ay, float bx,
                         float by) {
  float vx = bx - ax;
  float vy = by - ay;
  float wx = px - ax;
  float wy = py - ay;
  float len2 = vx * vx + vy * vy;
  float t = len2 > 0.0001f ? fclamp01((wx * vx + wy * vy) / len2) : 0.0f;
  float dx = px - (ax + t * vx);
  float dy = py - (ay + t * vy);
  return fast_sqrt(dx * dx + dy * dy);
}

/* Smoothstep AA edge from signed distance `d` (negative = inside). */
static float sd_alpha(float d, float feather) {
  return fclamp01(0.5f - d / feather);
}

static float sd_round_box(float px, float py, float cx, float cy, float hw,
                          float hh, float r) {
  float dx = fabs_f(px - cx) - (hw - r);
  float dy = fabs_f(py - cy) - (hh - r);
  float ox = fmax_f(dx, 0.0f);
  float oy = fmax_f(dy, 0.0f);
  float inside = fmin_f(fmax_f(dx, dy), 0.0f);
  return fast_sqrt(ox * ox + oy * oy) + inside - r;
}

static void blend_px(uint32_t *dst, float r, float g, float b, float a) {
  if (a <= 0.001f)
    return;
  uint32_t old = *dst;
  float dr = (float)(old & 0xFFU);
  float dg = (float)((old >> 8) & 0xFFU);
  float db = (float)((old >> 16) & 0xFFU);
  float da = (float)((old >> 24) & 0xFFU) / 128.0f;
  float oa = a + da * (1.0f - a);
  if (oa <= 0.001f)
    return;
  float nr = (r * a + dr * da * (1.0f - a)) / oa;
  float ng = (g * a + dg * da * (1.0f - a)) / oa;
  float nb = (b * a + db * da * (1.0f - a)) / oa;
  uint8_t ir = (uint8_t)(nr > 255.0f ? 255.0f : nr);
  uint8_t ig = (uint8_t)(ng > 255.0f ? 255.0f : ng);
  uint8_t ib = (uint8_t)(nb > 255.0f ? 255.0f : nb);
  uint8_t ia = (uint8_t)(oa * 128.0f + 0.5f);
  if (ia > 128)
    ia = 128;
  *dst = pack_tex_px(ir, ig, ib, ia);
}

/* Triangle wave in [-1, 1] for integer-only smooth ambient motion. */
static float tri_wave(int tick, int period) {
  int m = tick % period;
  if (m < 0)
    m += period;
  float p = (float)m / (float)period; /* 0..1 */
  if (p < 0.5f) {
    float t = p * 2.0f;
    return (t * t * (3.0f - 2.0f * t)) * 2.0f - 1.0f;
  }
  float t = (p - 0.5f) * 2.0f;
  return 1.0f - (t * t * (3.0f - 2.0f * t)) * 2.0f;
}

/* ===========================================================
 * Procedural texture generation (runs once at boot)
 * =========================================================== */

static void build_font_texture(void) {
  size_t bytes = (size_t)FONT_TEX_W * FONT_TEX_H * sizeof(uint32_t);
  uint32_t *mem = (uint32_t *)memalign(128, bytes);
  if (!mem)
    return;
  memset(mem, 0, bytes);

  int idx;
  for (idx = 0; idx < UI_FONT_COUNT; idx++) {
    int col = idx % FONT_COLS;
    int row = idx / FONT_COLS;
    int ox = col * FONT_CELL + 2; /* 2px gutter prevents filter bleed */
    int oy = row * FONT_CELL + 2;
    const ui_glyph_t *g = &UI_FONT_GLYPHS[idx];

    int gy;
    for (gy = 0; gy < UI_FONT_HEIGHT; gy++) {
      uint16_t bits = g->rows[gy];
      int gx;
      for (gx = 0; gx < 10; gx++) {
        if (bits & (uint16_t)(1U << (15 - gx))) {
          mem[(oy + gy) * FONT_TEX_W + (ox + gx)] =
              pack_tex_px(255, 255, 255, 128);
        }
      }
    }
  }

  FlushCache(0);
  tex_font.Width = FONT_TEX_W;
  tex_font.Height = FONT_TEX_H;
  tex_font.PSM = GS_PSM_CT32;
  tex_font.Filter = GS_FILTER_NEAREST;
  tex_font.Mem = (u32 *)mem;
  tex_font.Vram = gsKit_vram_alloc(
      gs, gsKit_texture_size(FONT_TEX_W, FONT_TEX_H, GS_PSM_CT32),
      GSKIT_ALLOC_USERBUFFER);
  if (tex_font.Vram != GSKIT_ALLOC_ERROR)
    gsKit_texture_upload(gs, &tex_font);
}

static void build_glow_texture(void) {
  size_t bytes = (size_t)GLOW_TEX_SIZE * GLOW_TEX_SIZE * sizeof(uint32_t);
  uint32_t *mem = (uint32_t *)memalign(128, bytes);
  if (!mem)
    return;
  memset(mem, 0, bytes);

  /* Store radial glow (full 64x64) where corners double as smooth rounded
   * discs for glows & bokeh. For rounded corners, top-left quadrant uses a
   * crisp SDF disc stored inside tex_atlas tile? Actually we render corners
   * directly from the upper half: keep tex_glow purely smooth radial. */
  float c = (float)GLOW_TEX_SIZE * 0.5f;
  int y, x;
  for (y = 0; y < GLOW_TEX_SIZE; y++) {
    for (x = 0; x < GLOW_TEX_SIZE; x++) {
      float dx = ((float)x + 0.5f - c) / (c - 1.0f);
      float dy = ((float)y + 0.5f - c) / (c - 1.0f);
      float d = fast_sqrt(dx * dx + dy * dy);
      float a = fclamp01(1.0f - d);
      a = a * a; /* soft natural falloff */
      mem[y * GLOW_TEX_SIZE + x] =
          pack_tex_px(255, 255, 255, (uint8_t)(a * 128.0f + 0.5f));
    }
  }

  FlushCache(0);
  tex_glow.Width = GLOW_TEX_SIZE;
  tex_glow.Height = GLOW_TEX_SIZE;
  tex_glow.PSM = GS_PSM_CT32;
  tex_glow.Filter = GS_FILTER_LINEAR;
  tex_glow.Mem = (u32 *)mem;
  tex_glow.Vram = gsKit_vram_alloc(
      gs, gsKit_texture_size(GLOW_TEX_SIZE, GLOW_TEX_SIZE, GS_PSM_CT32),
      GSKIT_ALLOC_USERBUFFER);
  if (tex_glow.Vram != GSKIT_ALLOC_ERROR)
    gsKit_texture_upload(gs, &tex_glow);
}

static void render_icon_tile(uint32_t *atlas, gfx_icon_t icon) {
  int tx = ((int)icon % ATLAS_COLS) * ATLAS_TILE;
  int ty = ((int)icon / ATLAS_COLS) * ATLAS_TILE;
  int x, y;
  const float c = 16.0f;

  for (y = 0; y < ATLAS_TILE; y++) {
    for (x = 0; x < ATLAS_TILE; x++) {
      float px = (float)x + 0.5f;
      float py = (float)y + 0.5f;
      uint32_t *out = &atlas[(ty + y) * ATLAS_TEX_W + (tx + x)];
      float dc = fast_sqrt((px - c) * (px - c) + (py - c) * (py - c));

      switch (icon) {
      case GFX_ICON_CROSS: {
        blend_px(out, 42, 118, 240, sd_alpha(dc - 13.0f, 1.4f));
        float d1 = dist_to_seg(px, py, 11.2f, 11.2f, 20.8f, 20.8f);
        float d2 = dist_to_seg(px, py, 20.8f, 11.2f, 11.2f, 20.8f);
        blend_px(out, 255, 255, 255,
                 sd_alpha(fmin_f(d1, d2) - 1.75f, 1.2f));
        break;
      }
      case GFX_ICON_CIRCLE: {
        blend_px(out, 224, 62, 86, sd_alpha(dc - 13.0f, 1.4f));
        float dr = fabs_f(dc - 6.6f);
        blend_px(out, 255, 255, 255, sd_alpha(dr - 1.55f, 1.2f));
        break;
      }
      case GFX_ICON_TRIANGLE: {
        blend_px(out, 34, 174, 114, sd_alpha(dc - 13.0f, 1.4f));
        float d1 = dist_to_seg(px, py, 16.0f, 9.6f, 9.4f, 20.8f);
        float d2 = dist_to_seg(px, py, 9.4f, 20.8f, 22.6f, 20.8f);
        float d3 = dist_to_seg(px, py, 22.6f, 20.8f, 16.0f, 9.6f);
        float dm = fmin_f(d1, fmin_f(d2, d3));
        blend_px(out, 255, 255, 255, sd_alpha(dm - 1.5f, 1.2f));
        break;
      }
      case GFX_ICON_SQUARE: {
        blend_px(out, 184, 82, 212, sd_alpha(dc - 13.0f, 1.4f));
        float db = fabs_f(sd_round_box(px, py, c, c, 6.2f, 6.2f, 1.0f));
        blend_px(out, 255, 255, 255, sd_alpha(db - 1.45f, 1.2f));
        break;
      }
      case GFX_ICON_USB: {
        /* Clean white-alpha icon (tinted at draw time). */
        float cap = sd_round_box(px, py, c, 8.0f, 5.2f, 3.8f, 1.2f);
        float body = sd_round_box(px, py, c, 19.0f, 7.2f, 7.8f, 2.2f);
        float hole1 = sd_round_box(px, py, 13.8f, 7.8f, 1.0f, 1.1f, 0.3f);
        float hole2 = sd_round_box(px, py, 18.2f, 7.8f, 1.0f, 1.1f, 0.3f);
        float stripe = sd_round_box(px, py, c, 19.0f, 3.0f, 0.8f, 0.3f);
        float shape = fmin_f(cap, body);
        float a = sd_alpha(shape, 1.2f);
        a *= (1.0f - sd_alpha(hole1, 0.9f) * 0.95f);
        a *= (1.0f - sd_alpha(hole2, 0.9f) * 0.95f);
        a *= (1.0f - sd_alpha(stripe, 0.9f) * 0.55f);
        blend_px(out, 255, 255, 255, a);
        break;
      }
      case GFX_ICON_HDD: {
        float drive = sd_round_box(px, py, c, c, 10.5f, 8.0f, 2.2f);
        float slot = sd_round_box(px, py, c, 20.5f, 7.2f, 1.0f, 0.4f);
        float led = fast_sqrt((px - 22.0f) * (px - 22.0f) +
                              (py - 12.2f) * (py - 12.2f)) -
                    1.5f;
        float platter = fast_sqrt((px - 13.0f) * (px - 13.0f) +
                                  (py - 13.5f) * (py - 13.5f));
        float a = sd_alpha(drive, 1.2f);
        a *= (1.0f - sd_alpha(slot, 0.9f) * 0.85f);
        a *= (1.0f - sd_alpha(led, 0.9f) * 0.8f);
        a *= (1.0f - sd_alpha(fabs_f(platter - 3.2f) - 0.8f, 0.9f) * 0.65f);
        blend_px(out, 255, 255, 255, a);
        break;
      }
      case GFX_ICON_DISC: {
        float outer = dc - 11.8f;
        float inner = dc - 3.8f;
        float ring = fabs_f(dc - 6.0f) - 0.65f;
        float a = sd_alpha(outer, 1.3f) * (1.0f - sd_alpha(inner, 1.1f));
        a *= (1.0f - sd_alpha(ring, 0.9f) * 0.35f);
        blend_px(out, 255, 255, 255, a);
        break;
      }
      case GFX_ICON_MANAGE: {
        float r1 = sd_round_box(px, py, c, 9.5f, 10.0f, 2.1f, 1.0f);
        float r2 = sd_round_box(px, py, c, 16.0f, 10.0f, 2.1f, 1.0f);
        float r3 = sd_round_box(px, py, c, 22.5f, 10.0f, 2.1f, 1.0f);
        blend_px(out, 255, 255, 255,
                 sd_alpha(fmin_f(r1, fmin_f(r2, r3)), 1.2f));
        break;
      }
      case GFX_ICON_EXIT: {
        float ring = fabs_f(dc - 9.4f) - 1.65f;
        float gap = (py < 13.5f && fabs_f(px - c) < 4.2f) ? 1.0f : 0.0f;
        float a = sd_alpha(ring, 1.2f) * (1.0f - gap);
        float stem = dist_to_seg(px, py, c, 5.5f, c, 15.0f) - 1.75f;
        a = fmax_f(a, sd_alpha(stem, 1.2f));
        blend_px(out, 255, 255, 255, a);
        break;
      }
      case GFX_ICON_CHECK: {
        blend_px(out, 255, 255, 255, sd_alpha(dc - 12.6f, 1.3f));
        float d1 = dist_to_seg(px, py, 10.0f, 16.4f, 14.2f, 20.6f);
        float d2 = dist_to_seg(px, py, 14.2f, 20.6f, 22.4f, 11.4f);
        float cut = sd_alpha(fmin_f(d1, d2) - 1.85f, 1.1f);
        uint32_t cur = *out;
        uint8_t cur_a = (uint8_t)((cur >> 24) & 0xFFU);
        uint8_t new_a = (uint8_t)((float)cur_a * (1.0f - cut * 0.92f));
        *out = (cur & 0x00FFFFFFU) | ((uint32_t)new_a << 24);
        break;
      }
      case GFX_ICON_WARN: {
        float d1 = dist_to_seg(px, py, c, 6.2f, 5.6f, 24.4f);
        float d2 = dist_to_seg(px, py, 5.6f, 24.4f, 26.4f, 24.4f);
        float d3 = dist_to_seg(px, py, 26.4f, 24.4f, c, 6.2f);
        float edge = fmin_f(d1, fmin_f(d2, d3)) - 1.8f;
        float stem = dist_to_seg(px, py, c, 12.4f, c, 18.2f) - 1.45f;
        float dot = fast_sqrt((px - c) * (px - c) + (py - 21.4f) * (py - 21.4f)) -
                    1.5f;
        float a = fmax_f(sd_alpha(edge, 1.2f),
                         fmax_f(sd_alpha(stem, 1.1f), sd_alpha(dot, 1.1f)));
        blend_px(out, 255, 255, 255, a);
        break;
      }
      case GFX_ICON_ERR: {
        float ring = fabs_f(dc - 11.2f) - 1.7f;
        float d1 = dist_to_seg(px, py, 11.6f, 11.6f, 20.4f, 20.4f) - 1.6f;
        float d2 = dist_to_seg(px, py, 20.4f, 11.6f, 11.6f, 20.4f) - 1.6f;
        blend_px(out, 255, 255, 255,
                 fmax_f(sd_alpha(ring, 1.2f),
                        sd_alpha(fmin_f(d1, d2), 1.1f)));
        break;
      }
      case GFX_ICON_CHECK_EMPTY: {
        float ring = fabs_f(dc - 9.8f) - 1.55f;
        blend_px(out, 255, 255, 255, sd_alpha(ring, 1.2f));
        break;
      }
      case GFX_ICON_CHECK_FULL: {
        float fill = sd_alpha(dc - 10.6f, 1.2f);
        float d1 = dist_to_seg(px, py, 11.0f, 16.4f, 14.6f, 19.8f);
        float d2 = dist_to_seg(px, py, 14.6f, 19.8f, 21.4f, 12.2f);
        float cut = sd_alpha(fmin_f(d1, d2) - 1.65f, 1.1f);
        uint8_t a = (uint8_t)(fill * (1.0f - cut * 0.92f) * 128.0f + 0.5f);
        if (a > 128)
          a = 128;
        *out = pack_tex_px(255, 255, 255, a);
        break;
      }
      case GFX_ICON_CHEVRON_R: {
        float d1 = dist_to_seg(px, py, 12.4f, 8.8f, 20.0f, 16.0f);
        float d2 = dist_to_seg(px, py, 20.0f, 16.0f, 12.4f, 23.2f);
        blend_px(out, 255, 255, 255,
                 sd_alpha(fmin_f(d1, d2) - 1.85f, 1.2f));
        break;
      }
      case GFX_ICON_LOGO: {
        /* Minimalist PlayStation-inspired geometric rounded prism emblem. */
        float plate = sd_round_box(px, py, c, c, 12.5f, 12.5f, 5.2f);
        float bar1 = sd_round_box(px, py, 10.5f, 19.5f, 1.6f, 4.5f, 0.8f);
        float bar2 = sd_round_box(px, py, 15.8f, 15.8f, 1.6f, 8.2f, 0.8f);
        float bar3 = sd_round_box(px, py, 21.2f, 12.6f, 1.6f, 11.4f, 0.8f);
        float bars = fmin_f(bar1, fmin_f(bar2, bar3));
        float a = sd_alpha(plate, 1.3f);
        float ba = sd_alpha(bars, 1.0f);
        uint8_t pa = (uint8_t)(a * (1.0f - ba * 0.9f) * 128.0f + 0.5f);
        if (pa > 128)
          pa = 128;
        *out = pack_tex_px(255, 255, 255, pa);
        break;
      }
      default:
        break;
      }
    }
  }
}

static void build_atlas_texture(void) {
  size_t bytes = (size_t)ATLAS_TEX_W * ATLAS_TEX_H * sizeof(uint32_t);
  uint32_t *mem = (uint32_t *)memalign(128, bytes);
  if (!mem)
    return;
  memset(mem, 0, bytes);

  int i;
  for (i = 0; i < GFX_ICON_COUNT; i++)
    render_icon_tile(mem, (gfx_icon_t)i);

  FlushCache(0);
  tex_atlas.Width = ATLAS_TEX_W;
  tex_atlas.Height = ATLAS_TEX_H;
  tex_atlas.PSM = GS_PSM_CT32;
  tex_atlas.Filter = GS_FILTER_LINEAR;
  tex_atlas.Mem = (u32 *)mem;
  tex_atlas.Vram = gsKit_vram_alloc(
      gs, gsKit_texture_size(ATLAS_TEX_W, ATLAS_TEX_H, GS_PSM_CT32),
      GSKIT_ALLOC_USERBUFFER);
  if (tex_atlas.Vram != GSKIT_ALLOC_ERROR)
    gsKit_texture_upload(gs, &tex_atlas);
}

/* ===========================================================
 * Public lifecycle
 * =========================================================== */

void gfx_init(void) {
  if (gfx_ready)
    return;

  dmaKit_init(D_CTRL_RELE_OFF, D_CTRL_MFD_OFF, D_CTRL_STS_UNSPEC, D_CTRL_STD_OFF,
              D_CTRL_RCYC_8, 1 << DMA_CHANNEL_GIF);
  dmaKit_chan_init(DMA_CHANNEL_GIF);

  gs = gsKit_init_global();
  gs->PSM = GS_PSM_CT24;
  gs->ZBuffering = GS_SETTING_OFF;
  gs->DoubleBuffering = GS_SETTING_ON;
  gs->PrimAlphaEnable = GS_SETTING_ON;
  gs->PrimAAEnable = GS_SETTING_OFF;
  gs->Dithering = GS_SETTING_ON;

  gsKit_init_screen(gs);
  gsKit_mode_switch(gs, GS_ONESHOT);
  gsKit_set_test(gs, GS_ZTEST_OFF);
  gsKit_set_test(gs, GS_ATEST_OFF);
  gsKit_set_primalpha(gs, GS_SETREG_ALPHA(0, 1, 0, 1, 0), 0);

  build_font_texture();
  build_glow_texture();
  build_atlas_texture();
  gfx_ready = 1;
}

float gfx_screen_h(void) { return gs ? (float)gs->Height : 448.0f; }

float gfx_safe_top(void) { return 20.0f; }

float gfx_safe_bottom(void) { return gfx_screen_h() - 20.0f; }

/* ===========================================================
 * Frame begin / end & classic PS2 navy glass backdrop
 * =========================================================== */

void gfx_begin_frame(int anim_tick) {
  if (!gfx_ready)
    return;

  float w = (float)gs->Width;
  float h = (float)gs->Height;
  float mid = h * 0.42f;

  gsKit_set_test(gs, GS_ZTEST_OFF);
  gsKit_set_test(gs, GS_ATEST_OFF);
  gsKit_set_primalpha(gs, GS_SETREG_ALPHA(0, 1, 0, 1, 0), 0);

  /* Smooth three-stop vertical PS2 sapphire gradient. */
  gfx_rect_grad_v(0.0f, 0.0f, w, mid, GFX_COL_BG_TOP, GFX_COL_BG_MID);
  gfx_rect_grad_v(0.0f, mid, w, h - mid, GFX_COL_BG_MID, GFX_COL_BG_BOT);

  /* Classic soft PS2 ambient light orbs. */
  float dx1 = 0.0f, dy1 = 0.0f, dx2 = 0.0f, dy2 = 0.0f;
  if (anim_tick >= 0) {
    dx1 = tri_wave(anim_tick, 220) * 18.0f;
    dy1 = tri_wave(anim_tick + 55, 260) * 12.0f;
    dx2 = tri_wave(anim_tick + 90, 240) * 20.0f;
    dy2 = tri_wave(anim_tick + 30, 280) * 14.0f;
  }

  gfx_glow(130.0f + dx1, 95.0f + dy1, 240.0f, GFX_COL_GLOW_BLUE);
  gfx_glow(520.0f + dx2, h - 80.0f + dy2, 230.0f, GFX_COL_GLOW_CYAN);
  gfx_glow(340.0f - dx1 * 0.6f, h * 0.48f, 180.0f,
           GFX_RGBA(32, 92, 198, 16));

  /* Subtle floating bokeh specks inspired by the PS2 OSD clouds. */
  if (anim_tick >= 0) {
    gfx_glow(88.0f + tri_wave(anim_tick, 180) * 16.0f,
             185.0f + tri_wave(anim_tick + 40, 210) * 22.0f, 22.0f,
             GFX_RGBA(120, 198, 255, 16));
    gfx_glow(565.0f + tri_wave(anim_tick + 70, 200) * 14.0f,
             135.0f + tri_wave(anim_tick + 15, 170) * 18.0f, 16.0f,
             GFX_RGBA(140, 218, 255, 14));
    gfx_glow(430.0f + tri_wave(anim_tick + 120, 230) * 24.0f,
             h - 140.0f + tri_wave(anim_tick + 80, 190) * 12.0f, 28.0f,
             GFX_RGBA(80, 180, 255, 12));
  }

  /* Subtle horizontal sheen across top edge. */
  gfx_rect_grad_h(0.0f, 0.0f, w, 2.0f, GFX_RGBA(60, 160, 255, 42),
                  GFX_RGBA(90, 220, 255, 18));
}

void gfx_end_frame(void) {
  if (!gfx_ready)
    return;
  gsKit_queue_exec(gs);
  gsKit_sync_flip(gs);
}

/* ===========================================================
 * Primitives & frosted glass helpers
 * =========================================================== */

void gfx_rect(float x, float y, float w, float h, gfx_col_t col) {
  if (!gfx_ready || w <= 0.0f || h <= 0.0f)
    return;
  gsKit_prim_sprite(gs, x, y, x + w, y + h, 1, gs_col(col));
}

void gfx_rect_grad_v(float x, float y, float w, float h, gfx_col_t top,
                     gfx_col_t bot) {
  if (!gfx_ready || w <= 0.0f || h <= 0.0f)
    return;
  uint64_t ct = gs_col(top);
  uint64_t cb = gs_col(bot);
  /* Z-order quad vertices for GS TRISTRIP: TL, TR, BL, BR. */
  gsKit_prim_quad_gouraud(gs, x, y, x + w, y, x, y + h, x + w, y + h, 1, ct, ct,
                          cb, cb);
}

void gfx_rect_grad_h(float x, float y, float w, float h, gfx_col_t left,
                     gfx_col_t right) {
  if (!gfx_ready || w <= 0.0f || h <= 0.0f)
    return;
  uint64_t cl = gs_col(left);
  uint64_t cr = gs_col(right);
  gsKit_prim_quad_gouraud(gs, x, y, x + w, y, x, y + h, x + w, y + h, 1, cl, cr,
                          cl, cr);
}

void gfx_line(float x1, float y1, float x2, float y2, gfx_col_t col) {
  if (!gfx_ready)
    return;
  gsKit_prim_line(gs, x1, y1, x2, y2, 1, gs_col(col));
}

void gfx_glow(float cx, float cy, float rad, gfx_col_t col) {
  if (!gfx_ready || tex_glow.Vram == GSKIT_ALLOC_ERROR || rad <= 0.0f)
    return;
  gsKit_prim_sprite_texture(gs, &tex_glow, cx - rad, cy - rad, 0.0f, 0.0f,
                            cx + rad, cy + rad, (float)GLOW_TEX_SIZE,
                            (float)GLOW_TEX_SIZE, 1, gs_tint(col));
}

/* Rounded rectangle using crisp chamfered GS strips (exact 1px accuracy,
 * zero texture bleed, works cleanly for any radius including pills). */
void gfx_round_rect(float x, float y, float w, float h, float r,
                    gfx_col_t col) {
  if (!gfx_ready || w <= 0.0f || h <= 0.0f)
    return;
  if (r < 0.0f)
    r = 0.0f;
  float max_r = fmin_f(w, h) * 0.5f;
  if (r > max_r)
    r = max_r;
  if (r < 1.5f) {
    gfx_rect(x, y, w, h, col);
    return;
  }

  /* Center horizontal body */
  gfx_rect(x, y + r, w, h - r * 2.0f, col);

  /* Smooth scanline rows for top & bottom circular arcs. */
  int ir = (int)(r + 0.5f);
  int i;
  for (i = 0; i < ir; i++) {
    float dy = r - ((float)i + 0.5f);
    float inset = r - fast_sqrt(r * r - dy * dy);
    float row_w = w - inset * 2.0f;
    if (row_w <= 0.0f)
      continue;
    gfx_rect(x + inset, y + (float)i, row_w, 1.0f, col);
    gfx_rect(x + inset, y + h - (float)i - 1.0f, row_w, 1.0f, col);
  }
}

void gfx_round_border(float x, float y, float w, float h, float r,
                      gfx_col_t col) {
  if (!gfx_ready || w <= 2.0f || h <= 2.0f)
    return;
  if (r > 1.5f) {
    float inset = fmin_f(r * 0.6f, 4.0f);
    /* Top & bottom edges */
    gfx_rect(x + inset, y, w - inset * 2.0f, 1.0f, col);
    gfx_rect(x + inset, y + h - 1.0f, w - inset * 2.0f, 1.0f, col);
    /* Left & right edges */
    gfx_rect(x, y + inset, 1.0f, h - inset * 2.0f, col);
    gfx_rect(x + w - 1.0f, y + inset, 1.0f, h - inset * 2.0f, col);
    /* Smooth corner bevels */
    gfx_line(x + 1.0f, y + inset, x + inset, y + 1.0f, col);
    gfx_line(x + w - inset - 1.0f, y + 1.0f, x + w - 2.0f, y + inset, col);
    gfx_line(x + 1.0f, y + h - inset - 1.0f, x + inset, y + h - 2.0f, col);
    gfx_line(x + w - inset - 1.0f, y + h - 2.0f, x + w - 2.0f,
             y + h - inset - 1.0f, col);
  } else {
    gfx_rect(x, y, w, 1.0f, col);
    gfx_rect(x, y + h - 1.0f, w, 1.0f, col);
    gfx_rect(x, y, 1.0f, h, col);
    gfx_rect(x + w - 1.0f, y, 1.0f, h, col);
  }
}

void gfx_glass_panel(float x, float y, float w, float h, float r,
                     gfx_col_t fill, gfx_col_t border, gfx_col_t stripe,
                     int draw_stripe) {
  if (!gfx_ready || w <= 0.0f || h <= 0.0f)
    return;

  /* Soft outer drop shadow */
  gfx_round_rect(x + 2.0f, y + 3.0f, w, h, r, GFX_COL_SHADOW);

  /* Main translucent glass fill */
  gfx_round_rect(x, y, w, h, r, fill);

  /* Subtle top glass reflection sheen */
  float sheen_h = fmin_f(h * 0.34f, 18.0f);
  if (sheen_h > 4.0f) {
    gfx_rect_grad_v(x + 4.0f, y + 1.0f, w - 8.0f, sheen_h, GFX_COL_GLASS_HI,
                    GFX_RGBA(255, 255, 255, 0));
  }

  /* Crisp outer glass border */
  gfx_round_border(x, y, w, h, r, border);

  /* Optional bright left accent stripe */
  if (draw_stripe) {
    float pad = fmin_f(r, 4.0f);
    gfx_round_rect(x + 2.0f, y + pad, 4.0f, h - pad * 2.0f, 2.0f, stripe);
  }
}

void gfx_progress_bar(float x, float y, float w, float h, int pct,
                      gfx_col_t fill_left, gfx_col_t fill_right,
                      gfx_col_t track_col) {
  if (!gfx_ready || w <= 0.0f || h <= 0.0f)
    return;
  if (pct < 0)
    pct = 0;
  if (pct > 100)
    pct = 100;

  float r = h * 0.5f;
  gfx_round_rect(x, y, w, h, r, track_col);
  gfx_round_border(x, y, w, h, r, GFX_RGBA(105, 165, 255, 28));

  if (pct > 0) {
    float inner_w = w - 2.0f;
    float fw = (inner_w * (float)pct) / 100.0f;
    float min_w = fmin_f(h, inner_w);
    if (fw < min_w)
      fw = min_w;

    float fy = y + 1.0f;
    float fh = h - 2.0f;
    /* Rounded solid caps + smooth horizontal gradient core */
    gfx_round_rect(x + 1.0f, fy, fw, fh, fh * 0.5f, fill_left);
    if (fw > fh) {
      gfx_rect_grad_h(x + 1.0f + fh * 0.35f, fy, fw - fh * 0.7f, fh, fill_left,
                      fill_right);
    }
    /* Crisp top glossy highlight strip */
    float gh = fh * 0.36f;
    if (gh >= 2.0f && fw > 10.0f) {
      gfx_rect(x + 5.0f, fy + 1.0f, fw - 10.0f, gh,
               GFX_RGBA(255, 255, 255, 36));
    }
    /* Leading glowing beacon tip when progressing */
    if (pct > 1 && pct < 100) {
      gfx_glow(x + fw, y + h * 0.5f, h * 1.15f, GFX_ALPHA(fill_right, 44));
    }
  }
}

float gfx_badge(float x, float y, float h, const char *text, gfx_col_t fg,
                gfx_col_t bg, float scale) {
  if (!gfx_ready || !text)
    return 0.0f;
  float tw = gfx_text_width(text, scale);
  float th = gfx_text_height(scale);
  float pad_x = 9.0f;
  float bw = tw + pad_x * 2.0f;
  gfx_round_rect(x, y, bw, h, h * 0.5f, bg);
  gfx_text(x + pad_x, y + (h - th) * 0.5f, scale, fg, text);
  return bw;
}

float gfx_badge_right(float right_x, float y, float h, const char *text,
                      gfx_col_t fg, gfx_col_t bg, float scale) {
  if (!gfx_ready || !text)
    return 0.0f;
  float tw = gfx_text_width(text, scale);
  float bw = tw + 18.0f;
  return gfx_badge(right_x - bw, y, h, text, fg, bg, scale);
}

void gfx_icon(gfx_icon_t icon, float x, float y, float size, gfx_col_t tint) {
  if (!gfx_ready || tex_atlas.Vram == GSKIT_ALLOC_ERROR)
    return;
  if ((unsigned)icon >= (unsigned)GFX_ICON_COUNT)
    return;
  float u1 = (float)(((int)icon % ATLAS_COLS) * ATLAS_TILE);
  float v1 = (float)(((int)icon / ATLAS_COLS) * ATLAS_TILE);
  gsKit_prim_sprite_texture(gs, &tex_atlas, x, y, u1, v1, x + size, y + size,
                            u1 + (float)ATLAS_TILE, v1 + (float)ATLAS_TILE, 2,
                            gs_tint(tint));
}

/* ===========================================================
 * Proportional sans-serif text renderer
 * =========================================================== */

float gfx_text_width(const char *text, float scale) {
  if (!text)
    return 0.0f;
  float w = 0.0f;
  while (*text) {
    unsigned char ch = (unsigned char)*text++;
    if (ch < UI_FONT_FIRST || ch > UI_FONT_LAST)
      ch = '?';
    w += (float)UI_FONT_GLYPHS[ch - UI_FONT_FIRST].advance * scale;
  }
  return w;
}

float gfx_text_height(float scale) { return 9.0f * scale; }

static void draw_text_impl(float x, float y, float scale, gfx_col_t col,
                           const char *text) {
  if (!gfx_ready || !text || tex_font.Vram == GSKIT_ALLOC_ERROR)
    return;
  /* Crisp nearest filtering at exact 1x, smooth linear when scaled. */
  tex_font.Filter = (fabs_f(scale - 1.0f) < 0.05f) ? GS_FILTER_NEAREST
                                                   : GS_FILTER_LINEAR;
  uint64_t tint = gs_tint(col);
  float cx = x;
  while (*text) {
    unsigned char ch = (unsigned char)*text++;
    if (ch < UI_FONT_FIRST || ch > UI_FONT_LAST)
      ch = '?';
    int idx = (int)ch - UI_FONT_FIRST;
    const ui_glyph_t *g = &UI_FONT_GLYPHS[idx];
    if (ch != ' ') {
      int gc = idx % FONT_COLS;
      int gr = idx / FONT_COLS;
      float u1 = (float)(gc * FONT_CELL + 2);
      float v1 = (float)(gr * FONT_CELL + 2);
      float gw = (float)g->advance;
      if (gw < 10.0f)
        gw = 10.0f;
      gsKit_prim_sprite_texture(gs, &tex_font, cx, y, u1, v1,
                                cx + gw * scale, y + (float)UI_FONT_HEIGHT * scale,
                                u1 + gw, v1 + (float)UI_FONT_HEIGHT, 3, tint);
    }
    cx += (float)g->advance * scale;
  }
}

void gfx_text(float x, float y, float scale, gfx_col_t col, const char *text) {
  draw_text_impl(x, y, scale, col, text);
}

void gfx_text_shadow(float x, float y, float scale, gfx_col_t col,
                     const char *text) {
  if (!text)
    return;
  draw_text_impl(x + 1.0f, y + 1.5f, scale, GFX_RGBA(0, 4, 14, 72), text);
  draw_text_impl(x, y, scale, col, text);
}

void gfx_text_right(float right_x, float y, float scale, gfx_col_t col,
                    const char *text) {
  float w = gfx_text_width(text, scale);
  gfx_text(right_x - w, y, scale, col, text);
}

void gfx_text_center(float cx, float y, float scale, gfx_col_t col,
                     const char *text) {
  float w = gfx_text_width(text, scale);
  gfx_text(cx - w * 0.5f, y, scale, col, text);
}

void gfx_text_fit(float x, float y, float max_w, float scale, gfx_col_t col,
                  const char *text) {
  if (!text)
    return;
  if (gfx_text_width(text, scale) <= max_w) {
    gfx_text(x, y, scale, col, text);
    return;
  }
  char buf[160];
  size_t len = strlen(text);
  if (len >= sizeof(buf))
    len = sizeof(buf) - 1;
  memcpy(buf, text, len);
  buf[len] = '\0';

  float ell_w = gfx_text_width("...", scale);
  while (len > 0 && gfx_text_width(buf, scale) + ell_w > max_w) {
    len--;
    buf[len] = '\0';
  }
  if (len + 3 < sizeof(buf)) {
    buf[len] = '.';
    buf[len + 1] = '.';
    buf[len + 2] = '.';
    buf[len + 3] = '\0';
  }
  gfx_text(x, y, scale, col, buf);
}
