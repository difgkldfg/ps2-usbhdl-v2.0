#ifndef PS2USBHDL_UI_GFX_H
#define PS2USBHDL_UI_GFX_H

#include <stdint.h>

/* RGBA color descriptor (RGB 0..255, alpha 0..128 matching PS2 GS range). */
typedef struct {
  uint8_t r;
  uint8_t g;
  uint8_t b;
  uint8_t a; /* 0 = transparent, 128 = opaque */
} gfx_col_t;

#define GFX_RGBA(r, g, b, a)                                                   \
  ((gfx_col_t){(uint8_t)(r), (uint8_t)(g), (uint8_t)(b), (uint8_t)(a)})
#define GFX_RGB(r, g, b) GFX_RGBA((r), (g), (b), 128)
#define GFX_ALPHA(c, a) GFX_RGBA((c).r, (c).g, (c).b, (a))

/* Classic Elegant PS2 Navy-Glass Palette (OPL / PS2 OSD inspired). */
#define GFX_COL_BG_TOP GFX_RGB(6, 15, 36)
#define GFX_COL_BG_MID GFX_RGB(11, 28, 66)
#define GFX_COL_BG_BOT GFX_RGB(5, 11, 27)
#define GFX_COL_GLOW_BLUE GFX_RGBA(36, 108, 224, 34)
#define GFX_COL_GLOW_CYAN GFX_RGBA(28, 168, 228, 24)

#define GFX_COL_GLASS GFX_RGBA(16, 33, 68, 102)
#define GFX_COL_GLASS_ALT GFX_RGBA(12, 26, 56, 94)
#define GFX_COL_GLASS_BAR GFX_RGBA(10, 22, 48, 112)
#define GFX_COL_GLASS_HI GFX_RGBA(190, 220, 255, 18)
#define GFX_COL_BORDER GFX_RGBA(110, 168, 255, 34)
#define GFX_COL_BORDER_HI GFX_RGBA(120, 212, 255, 84)
#define GFX_COL_SHADOW GFX_RGBA(0, 4, 14, 52)

#define GFX_COL_SEL_BG GFX_RGBA(26, 78, 168, 114)
#define GFX_COL_SEL_OK_BG GFX_RGBA(18, 68, 60, 102)
#define GFX_COL_TRACK GFX_RGBA(6, 14, 34, 108)

#define GFX_COL_TEXT GFX_RGB(238, 245, 255)
#define GFX_COL_MUTED GFX_RGB(168, 190, 220)
#define GFX_COL_DIM GFX_RGB(116, 142, 178)
#define GFX_COL_ACCENT GFX_RGB(88, 212, 255)
#define GFX_COL_ACCENT_DEEP GFX_RGB(34, 134, 242)
#define GFX_COL_OK GFX_RGB(72, 224, 144)
#define GFX_COL_OK_DEEP GFX_RGB(28, 158, 96)
#define GFX_COL_WARN GFX_RGB(255, 200, 74)
#define GFX_COL_WARN_DEEP GFX_RGB(214, 132, 28)
#define GFX_COL_ERR GFX_RGB(255, 96, 106)
#define GFX_COL_ERR_DEEP GFX_RGB(194, 42, 62)

#define GFX_COL_PS_CROSS GFX_RGB(48, 128, 248)
#define GFX_COL_PS_CIRCLE GFX_RGB(232, 68, 92)
#define GFX_COL_PS_TRI GFX_RGB(42, 182, 122)
#define GFX_COL_PS_SQUARE GFX_RGB(192, 88, 218)
#define GFX_COL_PS_NEUTRAL GFX_RGBA(44, 72, 122, 112)

/* Icons baked procedurally into the GPU RGBA32 atlas. */
typedef enum {
  GFX_ICON_CROSS = 0,
  GFX_ICON_CIRCLE,
  GFX_ICON_TRIANGLE,
  GFX_ICON_SQUARE,
  GFX_ICON_USB,
  GFX_ICON_HDD,
  GFX_ICON_DISC,
  GFX_ICON_MANAGE,
  GFX_ICON_EXIT,
  GFX_ICON_CHECK,
  GFX_ICON_WARN,
  GFX_ICON_ERR,
  GFX_ICON_CHECK_EMPTY,
  GFX_ICON_CHECK_FULL,
  GFX_ICON_CHEVRON_R,
  GFX_ICON_LOGO,
  GFX_ICON_COUNT
} gfx_icon_t;

/* Virtual logical coordinate system (scaled cleanly to NTSC 640x448 &
 * PAL 640x512 with CRT-safe overscan margins). */
#define GFX_SCREEN_W 640
#define GFX_SAFE_X 30
#define GFX_CONTENT_W (GFX_SCREEN_W - GFX_SAFE_X * 2) /* 580 px */

/* Initialize gsKit, DMA, font texture, and procedural icon atlas. */
void gfx_init(void);

/* Actual framebuffer height (448 NTSC, 512 PAL). */
float gfx_screen_h(void);

/* Safe content top/bottom bounds for vertical layout. */
float gfx_safe_top(void);
float gfx_safe_bottom(void);

/* Begin a new frame: renders deep PS2 navy gradient, ambient glows,
 * subtle horizon accent, and drifting bokeh orbs (pass anim_tick = -1
 * to keep static during heavy disk I/O). */
void gfx_begin_frame(int anim_tick);

/* Submit queued GPU draw commands and flip on VSync. */
void gfx_end_frame(void);

/* Basic shapes. */
void gfx_rect(float x, float y, float w, float h, gfx_col_t col);
void gfx_rect_grad_v(float x, float y, float w, float h, gfx_col_t top,
                     gfx_col_t bot);
void gfx_rect_grad_h(float x, float y, float w, float h, gfx_col_t left,
                     gfx_col_t right);
void gfx_line(float x1, float y1, float x2, float y2, gfx_col_t col);

/* Anti-aliased rounded rectangle (9-slice via GPU radial corner tex). */
void gfx_round_rect(float x, float y, float w, float h, float r, gfx_col_t col);
void gfx_round_border(float x, float y, float w, float h, float r,
                      gfx_col_t col);

/* Soft radial glow centered at (cx, cy) with radius `rad`. */
void gfx_glow(float cx, float cy, float rad, gfx_col_t col);

/* Signature elevated frosted glass card: drop shadow, translucent navy
 * surface, specular top sheen, crisp glass border, optional left stripe. */
void gfx_glass_panel(float x, float y, float w, float h, float r,
                     gfx_col_t fill, gfx_col_t border, gfx_col_t stripe,
                     int draw_stripe);

/* Rounded pill progress bar with gradient fill and subtle glossy sheen. */
void gfx_progress_bar(float x, float y, float w, float h, int pct,
                      gfx_col_t fill_left, gfx_col_t fill_right,
                      gfx_col_t track_col);

/* Rounded pill badge with centered text. Returns total drawn width. */
float gfx_badge(float x, float y, float h, const char *text, gfx_col_t fg,
                gfx_col_t bg, float scale);
float gfx_badge_right(float right_x, float y, float h, const char *text,
                      gfx_col_t fg, gfx_col_t bg, float scale);

/* Draw a crisp pre-rendered icon from the procedural atlas. */
void gfx_icon(gfx_icon_t icon, float x, float y, float size, gfx_col_t tint);

/* Proportional sans-serif text rendering. */
float gfx_text_width(const char *text, float scale);
float gfx_text_height(float scale);
void gfx_text(float x, float y, float scale, gfx_col_t col, const char *text);
void gfx_text_shadow(float x, float y, float scale, gfx_col_t col,
                     const char *text);
void gfx_text_right(float right_x, float y, float scale, gfx_col_t col,
                    const char *text);
void gfx_text_center(float cx, float y, float scale, gfx_col_t col,
                     const char *text);
void gfx_text_fit(float x, float y, float max_w, float scale, gfx_col_t col,
                  const char *text);

#endif
