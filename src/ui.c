#include <delaythread.h>
#include <kernel.h>
#include <libpad.h>
#include <stdio.h>
#include <string.h>

#include "ui.h"

/* ===========================================================
 * Tone color mapping
 * =========================================================== */

static gfx_col_t tone_main(ui_tone_t t) {
  switch (t) {
  case UI_TONE_OK:
    return GFX_COL_OK;
  case UI_TONE_WARN:
    return GFX_COL_WARN;
  case UI_TONE_ERR:
    return GFX_COL_ERR;
  case UI_TONE_MUTED:
    return GFX_COL_MUTED;
  default:
    return GFX_COL_ACCENT;
  }
}

static gfx_col_t tone_deep(ui_tone_t t) {
  switch (t) {
  case UI_TONE_OK:
    return GFX_COL_OK_DEEP;
  case UI_TONE_WARN:
    return GFX_COL_WARN_DEEP;
  case UI_TONE_ERR:
    return GFX_COL_ERR_DEEP;
  case UI_TONE_MUTED:
    return GFX_RGBA(44, 68, 108, 112);
  default:
    return GFX_COL_ACCENT_DEEP;
  }
}

static gfx_col_t tone_badge_fg(ui_tone_t t) {
  switch (t) {
  case UI_TONE_OK:
  case UI_TONE_WARN:
  case UI_TONE_ACCENT:
    return GFX_RGB(6, 16, 36);
  default:
    return GFX_COL_TEXT;
  }
}

static gfx_col_t tone_border(ui_tone_t t) {
  switch (t) {
  case UI_TONE_OK:
    return GFX_RGBA(72, 224, 144, 72);
  case UI_TONE_WARN:
    return GFX_RGBA(255, 200, 74, 78);
  case UI_TONE_ERR:
    return GFX_RGBA(255, 96, 106, 82);
  case UI_TONE_MUTED:
    return GFX_COL_BORDER;
  default:
    return GFX_COL_BORDER_HI;
  }
}

/* ===========================================================
 * Formatting helpers
 * =========================================================== */

void ui_fmt_size(uint32_t mb, char *out, size_t out_sz) {
  if (out_sz == 0)
    return;
  if (mb >= 1024U) {
    unsigned gb = (unsigned)(mb / 1024U);
    unsigned frac = (unsigned)(((uint64_t)(mb % 1024U) * 100ULL) / 1024ULL);
    snprintf(out, out_sz, "%u.%02u GB", gb, frac);
  } else {
    snprintf(out, out_sz, "%u MB", (unsigned)mb);
  }
}

void ui_fmt_time(unsigned secs, char *out, size_t out_sz) {
  if (out_sz == 0)
    return;
  if (secs >= 3600U) {
    snprintf(out, out_sz, "%u:%02u:%02u", secs / 3600U, (secs % 3600U) / 60U,
             secs % 60U);
  } else {
    snprintf(out, out_sz, "%u:%02u", secs / 60U, secs % 60U);
  }
}

void ui_short_path(const char *path, char *out, size_t out_sz) {
  if (out_sz == 0)
    return;
  if (!path) {
    out[0] = '\0';
    return;
  }
  const char *src = path;
  if (strncmp(src, "mass:/", 6) == 0)
    src += 6;
  size_t len = strlen(src);
  size_t max_len = out_sz - 1;
  if (len <= max_len) {
    memcpy(out, src, len + 1);
    return;
  }
  if (max_len <= 6) {
    memcpy(out, src, max_len);
    out[max_len] = '\0';
    return;
  }
  size_t head = (max_len - 3) / 3;
  size_t tail = max_len - 3 - head;
  memcpy(out, src, head);
  memcpy(out + head, "...", 3);
  memcpy(out + head + 3, src + (len - tail), tail);
  out[max_len] = '\0';
}

/* ===========================================================
 * Init & shared chrome
 * =========================================================== */

void ui_theme_init(void) {
  gfx_init();
  delay_ms(60);
}

void ui_draw_header(const char *section, const char *right_badge,
                    ui_tone_t badge_tone) {
  float x = (float)GFX_SAFE_X;
  float y = 14.0f;
  float w = (float)GFX_CONTENT_W;
  float h = 34.0f;

  gfx_glass_panel(x, y, w, h, 9.0f, GFX_COL_GLASS_BAR, GFX_COL_BORDER,
                  GFX_COL_ACCENT, 0);

  /* Brand logo + name */
  gfx_icon(GFX_ICON_LOGO, x + 10.0f, y + 6.0f, 22.0f, GFX_COL_ACCENT);
  float tx = x + 39.0f;
  float ty = y + (h - gfx_text_height(1.1f)) * 0.5f - 1.0f;
  gfx_text(tx, ty, 1.1f, GFX_COL_ACCENT, "ps2-usbhdl");
  tx += gfx_text_width("ps2-usbhdl", 1.1f);

  if (section && section[0] != '\0') {
    gfx_text(tx + 9.0f, ty + 1.0f, 1.0f, GFX_COL_DIM, "/");
    gfx_text(tx + 22.0f, ty + 1.0f, 1.0f, GFX_COL_TEXT, section);
  }

  if (right_badge && right_badge[0] != '\0') {
    gfx_col_t bg = (badge_tone == UI_TONE_ERR)
                       ? GFX_RGBA(190, 44, 62, 114)
                       : GFX_RGBA(22, 54, 108, 118);
    gfx_col_t fg =
        (badge_tone == UI_TONE_ERR) ? GFX_COL_TEXT : GFX_COL_ACCENT;
    gfx_badge_right(x + w - 9.0f, y + 7.0f, 20.0f, right_badge, fg, bg, 0.92f);
  }
}

void ui_draw_title(const char *title, ui_tone_t tone, const char *badge,
                   ui_tone_t badge_tone) {
  float x = (float)GFX_SAFE_X;
  float y = 58.0f;
  float w = (float)GFX_CONTENT_W;

  gfx_col_t tcol = (tone == UI_TONE_MUTED) ? GFX_COL_MUTED : GFX_COL_TEXT;
  if (tone == UI_TONE_ERR || tone == UI_TONE_WARN || tone == UI_TONE_OK ||
      tone == UI_TONE_ACCENT) {
    /* Subtle colored accent pip before title when semantic. */
    gfx_round_rect(x, y + 4.0f, 4.0f, 16.0f, 2.0f, tone_main(tone));
    gfx_text_shadow(x + 12.0f, y + 1.0f, 1.4f, tcol, title ? title : "");
  } else {
    gfx_text_shadow(x + 2.0f, y + 1.0f, 1.4f, tcol, title ? title : "");
  }

  if (badge && badge[0] != '\0') {
    gfx_badge_right(x + w, y + 1.0f, 21.0f, badge, tone_badge_fg(badge_tone),
                    tone_main(badge_tone), 0.92f);
  }
}

void ui_draw_footer_msg(const char *text) {
  float x = (float)GFX_SAFE_X;
  float h = 32.0f;
  float y = gfx_screen_h() - h - 14.0f;
  float w = (float)GFX_CONTENT_W;

  gfx_glass_panel(x, y, w, h, 8.0f, GFX_COL_GLASS_BAR, GFX_COL_BORDER,
                  GFX_COL_ACCENT, 0);
  if (text && text[0] != '\0') {
    gfx_text_fit(x + 14.0f, y + (h - gfx_text_height(0.95f)) * 0.5f - 1.0f,
                 w - 28.0f, 0.95f, GFX_COL_MUTED, text);
  }
}

void ui_draw_footer_keys(const ui_key_hint_t *keys, int count) {
  float x = (float)GFX_SAFE_X;
  float h = 32.0f;
  float y = gfx_screen_h() - h - 14.0f;
  float w = (float)GFX_CONTENT_W;

  gfx_glass_panel(x, y, w, h, 8.0f, GFX_COL_GLASS_BAR, GFX_COL_BORDER,
                  GFX_COL_ACCENT, 0);

  float cx = x + 12.0f;
  float cy = y + (h - gfx_text_height(0.95f)) * 0.5f - 1.0f;
  int i;
  for (i = 0; i < count; i++) {
    float key_w = 0.0f;
    switch (keys[i].kind) {
    case UI_KEY_DPAD:
      key_w = gfx_badge(cx, y + 6.0f, 20.0f, "D-PAD", GFX_COL_TEXT,
                        GFX_COL_PS_NEUTRAL, 0.85f);
      cx += key_w + 7.0f;
      break;
    case UI_KEY_CROSS:
      gfx_icon(GFX_ICON_CROSS, cx, y + 6.0f, 20.0f, GFX_RGB(255, 255, 255));
      cx += 26.0f;
      break;
    case UI_KEY_CIRCLE:
      gfx_icon(GFX_ICON_CIRCLE, cx, y + 6.0f, 20.0f, GFX_RGB(255, 255, 255));
      cx += 26.0f;
      break;
    case UI_KEY_TRIANGLE:
      gfx_icon(GFX_ICON_TRIANGLE, cx, y + 6.0f, 20.0f, GFX_RGB(255, 255, 255));
      cx += 26.0f;
      break;
    case UI_KEY_SQUARE:
      gfx_icon(GFX_ICON_SQUARE, cx, y + 6.0f, 20.0f, GFX_RGB(255, 255, 255));
      cx += 26.0f;
      break;
    }

    if (keys[i].label) {
      gfx_text(cx, cy, 0.95f, GFX_COL_TEXT, keys[i].label);
      cx += gfx_text_width(keys[i].label, 0.95f) + 20.0f;
    }
    if (cx > x + w - 24.0f)
      break;
  }
}

/* ===========================================================
 * Timing and controller input
 * =========================================================== */

void delay_ms(int ms) { DelayThread(ms * 1000); }

static char pad_buf[256] __attribute__((aligned(64)));
static int pad_inited = 0;

int pad_init(void) {
  if (pad_inited)
    return 1;

  padInit(0);
  if (padPortOpen(0, 0, pad_buf) == 0)
    return 0;

  int retries = 30;
  while (retries-- > 0) {
    int state = padGetState(0, 0);
    if (state == PAD_STATE_STABLE) {
      pad_inited = 1;
      return 1;
    }
    if (state == PAD_STATE_DISCONN)
      return 0;
    delay_ms(100);
  }
  return 0;
}

static int pad_snapshot(void) {
  struct padButtonStatus pad;
  int tries = 10;
  while (tries-- > 0) {
    if (padRead(0, 0, &pad) != 0)
      return (~pad.btns) & 0xFFFF;
    delay_ms(10);
  }
  return 0;
}

void wait_for_any_button(void) {
  if (!pad_init()) {
    SleepThread();
    return;
  }
  int prev_pressed = pad_snapshot();
  for (;;) {
    struct padButtonStatus pad;
    if (padRead(0, 0, &pad) != 0) {
      int pressed = (~pad.btns) & 0xFFFF;
      int newly = pressed & ~prev_pressed;
      prev_pressed = pressed;
      if (newly)
        return;
    }
    delay_ms(40);
  }
}

static int cancel_prev_pressed = 0;

void ui_cancel_reset(void) { cancel_prev_pressed = 0; }

int ui_poll_cancel(void) {
  struct padButtonStatus pad;
  if (padRead(0, 0, &pad) != 0) {
    int pressed = (~pad.btns) & 0xFFFF;
    int newly = pressed & ~cancel_prev_pressed;
    cancel_prev_pressed = pressed;
    if (newly & PAD_TRIANGLE)
      return 1;
  }
  return 0;
}

/* ===========================================================
 * Boot splash / status / HDD card screens
 * =========================================================== */

void ui_boot_render(int step, int total, const char *label, ui_tone_t tone,
                    const char *errors[], int err_count,
                    const char *footer_msg) {
  gfx_begin_frame(step * 12);
  ui_draw_header("Startup", "PS2 HDD Installer", UI_TONE_ACCENT);

  float h = gfx_screen_h();
  float card_w = 500.0f;
  float card_x = (GFX_SCREEN_W - card_w) * 0.5f;
  float card_y = (h < 470.0f) ? 74.0f : 96.0f;

  /* Hero branding glass card */
  gfx_glass_panel(card_x, card_y, card_w, 152.0f, 14.0f, GFX_COL_GLASS,
                  GFX_COL_BORDER_HI, GFX_COL_ACCENT, 0);
  gfx_glow(GFX_SCREEN_W * 0.5f, card_y + 44.0f, 70.0f,
           GFX_RGBA(56, 158, 255, 42));
  gfx_icon(GFX_ICON_LOGO, GFX_SCREEN_W * 0.5f - 24.0f, card_y + 20.0f, 48.0f,
           GFX_COL_ACCENT);
  gfx_text_center(GFX_SCREEN_W * 0.5f, card_y + 78.0f, 1.8f, GFX_COL_TEXT,
                  "ps2-usbhdl");
  gfx_text_center(GFX_SCREEN_W * 0.5f, card_y + 107.0f, 1.0f, GFX_COL_ACCENT,
                  "Direct USB-to-HDD PlayStation 2 Game Installer");
  gfx_text_center(GFX_SCREEN_W * 0.5f, card_y + 126.0f, 0.9f, GFX_COL_MUTED,
                  "HDLoader & OPL Compatible   |   No PC or Ethernet Required");

  /* Boot progress glass card */
  float py = card_y + 170.0f;
  int pct = (total > 0) ? (step * 100) / total : 0;
  char cnt[32];
  snprintf(cnt, sizeof(cnt), "%d / %d", step, total);

  gfx_glass_panel(card_x, py, card_w, 72.0f, 12.0f, GFX_COL_GLASS,
                  tone_border(tone), tone_main(tone), 1);
  gfx_text(card_x + 20.0f, py + 15.0f, 1.0f, GFX_COL_TEXT,
           label ? label : "Initializing...");
  gfx_badge_right(card_x + card_w - 16.0f, py + 12.0f, 20.0f, cnt,
                  tone_badge_fg(tone), tone_main(tone), 0.9f);
  gfx_progress_bar(card_x + 20.0f, py + 43.0f, card_w - 40.0f, 13.0f, pct,
                   tone_deep(tone), tone_main(tone), GFX_COL_TRACK);

  if (errors && err_count > 0) {
    float ey = py + 84.0f;
    int i;
    for (i = 0; i < err_count && ey < h - 76.0f; i++) {
      gfx_glass_panel(card_x, ey, card_w, 24.0f, 6.0f,
                      GFX_RGBA(64, 18, 28, 108), GFX_RGBA(255, 96, 106, 80),
                      GFX_COL_ERR, 1);
      gfx_text_fit(card_x + 16.0f, ey + 6.0f, card_w - 28.0f, 0.9f,
                   GFX_COL_ERR, errors[i]);
      ey += 28.0f;
    }
  }

  ui_draw_footer_msg(footer_msg ? footer_msg
                                : "Initializing PlayStation 2 hardware...");
  gfx_end_frame();
}

void ui_show_message(const char *section, const char *hdd_badge,
                     const char *title, const char *title_badge,
                     ui_tone_t tone, gfx_icon_t icon, const char *heading,
                     const char *line1, const char *line2,
                     const char *footer_msg) {
  gfx_begin_frame(16);
  ui_draw_header(section, hdd_badge,
                 (hdd_badge && strcmp(hdd_badge, "HDD N/A") == 0)
                     ? UI_TONE_ERR
                     : UI_TONE_ACCENT);
  ui_draw_title(title, tone, title_badge, tone);

  float h = gfx_screen_h();
  float cw = 520.0f;
  float ch = 158.0f;
  float cx = (GFX_SCREEN_W - cw) * 0.5f;
  float cy = 96.0f + ((h - 156.0f) - ch) * 0.42f;
  if (cy < 100.0f)
    cy = 100.0f;

  gfx_col_t accent = tone_main(tone);
  gfx_glass_panel(cx, cy, cw, ch, 14.0f, GFX_COL_GLASS, tone_border(tone),
                  accent, 1);

  /* Status icon + glowing halo */
  gfx_glow(cx + 46.0f, cy + 52.0f, 38.0f, GFX_ALPHA(accent, 34));
  gfx_icon(icon, cx + 26.0f, cy + 32.0f, 40.0f, accent);

  if (heading && heading[0] != '\0') {
    gfx_text_shadow(cx + 82.0f, cy + 38.0f, 1.3f, accent, heading);
  }
  gfx_line(cx + 22.0f, cy + 84.0f, cx + cw - 22.0f, cy + 84.0f, GFX_COL_BORDER);

  if (line1 && line1[0] != '\0')
    gfx_text_fit(cx + 24.0f, cy + 98.0f, cw - 48.0f, 1.0f, GFX_COL_TEXT, line1);
  if (line2 && line2[0] != '\0')
    gfx_text_fit(cx + 24.0f, cy + 122.0f, cw - 48.0f, 0.96f, GFX_COL_MUTED,
                 line2);

  ui_draw_footer_msg(footer_msg ? footer_msg
                                : "Press any button to return to the main menu");
  gfx_end_frame();
}

void ui_usb_scan_render(const char *hdd_badge, int pct) {
  gfx_begin_frame(pct * 2);
  ui_draw_header("Install from USB", hdd_badge, UI_TONE_ACCENT);
  ui_draw_title("Scanning USB Drive", UI_TONE_ACCENT, "SCANNING",
                UI_TONE_ACCENT);

  float cw = 520.0f;
  float ch = 152.0f;
  float cx = (GFX_SCREEN_W - cw) * 0.5f;
  float cy = 128.0f;

  gfx_glass_panel(cx, cy, cw, ch, 14.0f, GFX_COL_GLASS, GFX_COL_BORDER_HI,
                  GFX_COL_ACCENT, 1);
  gfx_glow(cx + 46.0f, cy + 48.0f, 38.0f, GFX_RGBA(64, 196, 255, 36));
  gfx_icon(GFX_ICON_USB, cx + 26.0f, cy + 28.0f, 40.0f, GFX_COL_ACCENT);

  gfx_text_shadow(cx + 82.0f, cy + 30.0f, 1.25f, GFX_COL_TEXT,
                  "Detecting USB Storage...");
  gfx_text(cx + 82.0f, cy + 56.0f, 0.95f, GFX_COL_MUTED,
           "Checking mass:/ root, /DVD/, and /CD/ for FAT32 or exFAT ISOs");

  gfx_progress_bar(cx + 26.0f, cy + 102.0f, cw - 52.0f, 14.0f, pct,
                   GFX_COL_ACCENT_DEEP, GFX_COL_ACCENT, GFX_COL_TRACK);

  char pct_lbl[16];
  snprintf(pct_lbl, sizeof(pct_lbl), "%d%%", pct);
  gfx_text_right(cx + cw - 26.0f, cy + 122.0f, 0.9f, GFX_COL_MUTED, pct_lbl);
  gfx_text(cx + 26.0f, cy + 122.0f, 0.9f, GFX_COL_DIM,
           "Waiting for USB mass-storage device to mount...");

  ui_draw_footer_msg("Please wait - scanning connected USB device...");
  gfx_end_frame();
}

void ui_draw_hdd_card(float y, const ui_hdd_info_t *info) {
  float x = (float)GFX_SAFE_X;
  float w = (float)GFX_CONTENT_W;
  float h = 72.0f;

  if (!info || !info->present) {
    gfx_glass_panel(x, y, w, h, 12.0f, GFX_COL_GLASS,
                    tone_border(UI_TONE_ERR), GFX_COL_ERR, 1);
    gfx_icon(GFX_ICON_HDD, x + 18.0f, y + 20.0f, 32.0f, GFX_COL_ERR);
    gfx_text_shadow(x + 62.0f, y + 18.0f, 1.15f, GFX_COL_ERR,
                    "No APA-formatted HDD Detected");
    gfx_text(x + 62.0f, y + 42.0f, 0.95f, GFX_COL_MUTED,
             "Check your Network Adapter / HDD and power-cycle the PS2.");
    return;
  }

  uint32_t used_mb =
      (info->total_mb > info->free_mb) ? (info->total_mb - info->free_mb) : 0;
  int used_pct = info->total_mb > 0
                     ? (int)(((uint64_t)used_mb * 100ULL) / info->total_mb)
                     : 0;
  if (used_pct < 0)
    used_pct = 0;
  if (used_pct > 100)
    used_pct = 100;

  ui_tone_t bar_tone = UI_TONE_ACCENT;
  if (used_pct >= 90)
    bar_tone = UI_TONE_ERR;
  else if (used_pct >= 75)
    bar_tone = UI_TONE_WARN;

  char free_s[24], total_s[24], max_s[24];
  ui_fmt_size(info->free_mb, free_s, sizeof(free_s));
  ui_fmt_size(info->total_mb, total_s, sizeof(total_s));
  ui_fmt_size(info->max_part_mb, max_s, sizeof(max_s));

  char cap[64];
  snprintf(cap, sizeof(cap), "%s free  /  %s", free_s, total_s);
  char pct_s[20];
  snprintf(pct_s, sizeof(pct_s), "%d%% used", used_pct);
  char meta[136];
  snprintf(meta, sizeof(meta), "Max part: %s   |   PFS (%d): %s", max_s,
           info->pfs_count, info->pfs_summary);

  gfx_glass_panel(x, y, w, h, 12.0f, GFX_COL_GLASS, GFX_COL_BORDER,
                  tone_main(bar_tone), 1);
  gfx_glow(x + 34.0f, y + 36.0f, 30.0f, GFX_RGBA(64, 180, 255, 24));
  gfx_icon(GFX_ICON_HDD, x + 18.0f, y + 14.0f, 30.0f, GFX_COL_ACCENT);

  gfx_text(x + 58.0f, y + 12.0f, 0.92f, GFX_COL_ACCENT, "INTERNAL HDD");
  gfx_text_right(x + w - 16.0f, y + 11.0f, 1.05f, GFX_COL_TEXT, cap);

  gfx_progress_bar(x + 58.0f, y + 31.0f, w - 148.0f, 12.0f, used_pct,
                   tone_deep(bar_tone), tone_main(bar_tone), GFX_COL_TRACK);
  gfx_text_right(x + w - 16.0f, y + 31.0f, 0.92f, GFX_COL_MUTED, pct_s);

  gfx_text_fit(x + 58.0f, y + 49.0f, w - 76.0f, 0.88f, GFX_COL_DIM, meta);
}

void ui_show_no_pad(const ui_hdd_info_t *hdd) {
  gfx_begin_frame(0);
  ui_draw_header("Controller Required", "No Pad", UI_TONE_ERR);
  ui_draw_title("No Controller Detected", UI_TONE_ERR, "STOPPED", UI_TONE_ERR);
  ui_draw_hdd_card(94.0f, hdd);

  float cw = (float)GFX_CONTENT_W;
  gfx_glass_panel((float)GFX_SAFE_X, 184.0f, cw, 130.0f, 14.0f, GFX_COL_GLASS,
                  tone_border(UI_TONE_ERR), GFX_COL_ERR, 1);
  gfx_icon(GFX_ICON_ERR, (float)GFX_SAFE_X + 24.0f, 224.0f, 40.0f, GFX_COL_ERR);
  gfx_text_shadow((float)GFX_SAFE_X + 80.0f, 220.0f, 1.3f, GFX_COL_ERR,
                  "DualShock 2 Not Found");
  gfx_text((float)GFX_SAFE_X + 80.0f, 248.0f, 1.0f, GFX_COL_TEXT,
           "No controller responded on port 1.");
  gfx_text((float)GFX_SAFE_X + 80.0f, 270.0f, 0.95f, GFX_COL_MUTED,
           "Connect a DualShock 2 controller and restart ps2-usbhdl.");

  ui_draw_footer_msg("Connect a controller to port 1 and restart");
  gfx_end_frame();
}

void ui_show_exit(void) {
  gfx_begin_frame(48);
  ui_draw_header("Exit", "Goodbye", UI_TONE_ACCENT);
  ui_draw_title("Session Finished", UI_TONE_ACCENT, "READY", UI_TONE_OK);

  float cw = 500.0f;
  float cx = (GFX_SCREEN_W - cw) * 0.5f;
  gfx_glass_panel(cx, 128.0f, cw, 148.0f, 14.0f, GFX_COL_GLASS,
                  GFX_COL_BORDER_HI, GFX_COL_ACCENT, 1);
  gfx_glow(GFX_SCREEN_W * 0.5f, 174.0f, 52.0f, GFX_RGBA(64, 184, 255, 34));
  gfx_icon(GFX_ICON_CHECK, GFX_SCREEN_W * 0.5f - 20.0f, 154.0f, 40.0f,
           GFX_COL_OK);
  gfx_text_center(GFX_SCREEN_W * 0.5f, 206.0f, 1.3f, GFX_COL_TEXT,
                  "Thanks for using ps2-usbhdl");
  gfx_text_center(GFX_SCREEN_W * 0.5f, 234.0f, 0.95f, GFX_COL_MUTED,
                  "Launch Open PS2 Loader (OPL) to enjoy your installed games.");

  ui_draw_footer_msg("Press any button to exit");
  gfx_end_frame();
}

/* ===========================================================
 * Main Menu
 * =========================================================== */

int pick_mode(const char *hdd_badge, const ui_hdd_info_t *hdd) {
  if (!pad_init())
    return -1;

  static const char *labels[] = {
      "Install games from USB",
      "Manage installed games",
      "Exit",
  };
  static const char *descs[] = {
      "Scan /, /DVD/, /CD/ for FAT32, exFAT, split & DVD9 images",
      "Browse installed HDLoader titles with sizes and remove games",
      "Return safely back to uLaunchELF or system browser",
  };
  static const char *badges[] = {
      "USB -> HDD",
      "HDD LIST",
      "RETURN",
  };
  static const gfx_icon_t icons[] = {
      GFX_ICON_USB,
      GFX_ICON_MANAGE,
      GFX_ICON_EXIT,
  };
  static const ui_key_hint_t keys[] = {
      {UI_KEY_DPAD, "Move"},
      {UI_KEY_CROSS, "Select"},
      {UI_KEY_TRIANGLE, "Exit"},
  };
  enum { COUNT = 3 };

  int idx = 0;
  int prev_pressed = pad_snapshot();
  int anim = 0;
  int dirty = 1;

  for (;;) {
    if (dirty || (anim % 4 == 0)) {
      gfx_begin_frame(anim);
      ui_draw_header("Main Menu", hdd_badge,
                     hdd && hdd->present ? UI_TONE_ACCENT : UI_TONE_ERR);
      ui_draw_title("Main Menu", UI_TONE_ACCENT,
                    hdd && hdd->present ? "READY" : "NO HDD",
                    hdd && hdd->present ? UI_TONE_OK : UI_TONE_ERR);
      ui_draw_hdd_card(90.0f, hdd);

      float x = (float)GFX_SAFE_X;
      float w = (float)GFX_CONTENT_W;
      float base_y = 178.0f;
      float card_h = 60.0f;
      float gap = 10.0f;

      int i;
      for (i = 0; i < COUNT; i++) {
        float y = base_y + (float)i * (card_h + gap);
        int active = (i == idx);
        gfx_col_t fill = active ? GFX_COL_SEL_BG : GFX_COL_GLASS;
        gfx_col_t border = active ? GFX_COL_BORDER_HI : GFX_COL_BORDER;
        gfx_col_t stripe =
            active ? (i == 2 ? GFX_COL_WARN : GFX_COL_ACCENT) : GFX_COL_DIM;
        gfx_col_t icon_col = active
                                 ? (i == 2 ? GFX_COL_WARN : GFX_COL_ACCENT)
                                 : GFX_COL_MUTED;

        gfx_glass_panel(x, y, w, card_h, 11.0f, fill, border, stripe, active);

        if (active) {
          gfx_glow(x + 36.0f, y + card_h * 0.5f, 34.0f,
                   GFX_ALPHA(icon_col, 34));
        }
        gfx_round_rect(x + 16.0f, y + 12.0f, 36.0f, 36.0f, 9.0f,
                       active ? GFX_RGBA(12, 34, 76, 112)
                              : GFX_RGBA(8, 20, 44, 96));
        gfx_icon(icons[i], x + 22.0f, y + 18.0f, 24.0f, icon_col);

        gfx_text_shadow(x + 66.0f, y + 13.0f, 1.2f, GFX_COL_TEXT, labels[i]);
        gfx_text_fit(x + 66.0f, y + 36.0f, w - 180.0f, 0.92f,
                     active ? GFX_COL_ACCENT : GFX_COL_MUTED, descs[i]);

        if (active) {
          gfx_badge_right(x + w - 34.0f, y + 20.0f, 20.0f, badges[i],
                          GFX_RGB(6, 16, 36), stripe, 0.85f);
          gfx_icon(GFX_ICON_CHEVRON_R, x + w - 28.0f, y + 20.0f, 20.0f,
                   GFX_COL_TEXT);
        }
      }

      gfx_text((float)GFX_SAFE_X + 2.0f, gfx_screen_h() - 64.0f, 0.88f,
               GFX_COL_DIM,
               "Tip: Plug in a FAT32 or exFAT USB stick containing PS2 ISOs.");
      ui_draw_footer_keys(keys, 3);
      gfx_end_frame();
      dirty = 0;
    }

    struct padButtonStatus pad;
    if (padRead(0, 0, &pad) != 0) {
      int pressed = (~pad.btns) & 0xFFFF;
      int newly = pressed & ~prev_pressed;
      prev_pressed = pressed;

      if (newly & PAD_UP) {
        idx = (idx + COUNT - 1) % COUNT;
        dirty = 1;
      }
      if (newly & PAD_DOWN) {
        idx = (idx + 1) % COUNT;
        dirty = 1;
      }
      if (newly & PAD_CROSS)
        return idx == 2 ? -1 : idx;
      if (newly & PAD_TRIANGLE)
        return -1;
    }
    anim++;
    delay_ms(32);
  }
}

/* ===========================================================
 * Modal replace confirmation
 * =========================================================== */

int confirm_replace(const char *partition_name) {
  if (!pad_init())
    return 0;

  static const ui_key_hint_t keys[] = {
      {UI_KEY_CROSS, "Replace existing"},
      {UI_KEY_CIRCLE, "Keep existing"},
      {UI_KEY_TRIANGLE, "Cancel"},
  };

  gfx_begin_frame(20);
  ui_draw_header("Replace Existing", "Confirmation", UI_TONE_WARN);
  ui_draw_title("Game Already Installed", UI_TONE_WARN, "ACTION NEEDED",
                UI_TONE_WARN);

  float cw = 520.0f;
  float cx = (GFX_SCREEN_W - cw) * 0.5f;
  float cy = 104.0f;

  gfx_glass_panel(cx, cy, cw, 224.0f, 14.0f, GFX_COL_GLASS,
                  tone_border(UI_TONE_WARN), GFX_COL_WARN, 1);
  gfx_glow(cx + 46.0f, cy + 48.0f, 36.0f, GFX_RGBA(255, 200, 74, 34));
  gfx_icon(GFX_ICON_WARN, cx + 26.0f, cy + 28.0f, 40.0f, GFX_COL_WARN);

  gfx_text_shadow(cx + 80.0f, cy + 28.0f, 1.25f, GFX_COL_WARN,
                  "Existing HDL Partition Found");
  gfx_text(cx + 80.0f, cy + 54.0f, 0.94f, GFX_COL_MUTED,
           "Replacing removes the old copy before streaming the new ISO.");

  /* Highlighted partition name box */
  gfx_round_rect(cx + 24.0f, cy + 84.0f, cw - 48.0f, 34.0f, 8.0f,
                 GFX_RGBA(6, 14, 34, 114));
  gfx_round_border(cx + 24.0f, cy + 84.0f, cw - 48.0f, 34.0f, 8.0f,
                   GFX_COL_BORDER);
  gfx_icon(GFX_ICON_DISC, cx + 34.0f, cy + 91.0f, 20.0f, GFX_COL_WARN);
  gfx_text_fit(cx + 62.0f, cy + 95.0f, cw - 98.0f, 1.05f, GFX_COL_TEXT,
               partition_name ? partition_name : "(unknown)");

  /* Two clear side-by-side button action cards */
  float bw = (cw - 60.0f) * 0.5f;
  float by = cy + 136.0f;

  gfx_glass_panel(cx + 24.0f, by, bw, 62.0f, 10.0f, GFX_RGBA(92, 62, 16, 106),
                  tone_border(UI_TONE_WARN), GFX_COL_WARN, 0);
  gfx_icon(GFX_ICON_CROSS, cx + 38.0f, by + 18.0f, 26.0f,
           GFX_RGB(255, 255, 255));
  gfx_text(cx + 74.0f, by + 16.0f, 1.08f, GFX_COL_WARN, "Replace Game");
  gfx_text(cx + 74.0f, by + 36.0f, 0.85f, GFX_COL_MUTED, "Delete old & install");

  gfx_glass_panel(cx + 36.0f + bw, by, bw, 62.0f, 10.0f,
                  GFX_RGBA(16, 66, 52, 106), tone_border(UI_TONE_OK),
                  GFX_COL_OK, 0);
  gfx_icon(GFX_ICON_CIRCLE, cx + 50.0f + bw, by + 18.0f, 26.0f,
           GFX_RGB(255, 255, 255));
  gfx_text(cx + 86.0f + bw, by + 16.0f, 1.08f, GFX_COL_OK, "Keep Existing");
  gfx_text(cx + 86.0f + bw, by + 36.0f, 0.85f, GFX_COL_MUTED,
           "Leave HDD untouched");

  ui_draw_footer_keys(keys, 3);
  gfx_end_frame();

  int prev_pressed = pad_snapshot();
  for (;;) {
    struct padButtonStatus pad;
    if (padRead(0, 0, &pad) != 0) {
      int pressed = (~pad.btns) & 0xFFFF;
      int newly = pressed & ~prev_pressed;
      prev_pressed = pressed;

      if (newly & PAD_CROSS)
        return 1;
      if (newly & (PAD_CIRCLE | PAD_TRIANGLE))
        return 0;
    }
    delay_ms(40);
  }
}

/* ===========================================================
 * Scrollable Multi-Select Picker
 * =========================================================== */

#define UI_REPEAT_DELAY_MS 360
#define UI_REPEAT_RATE_MS 120
#define UI_POLL_MS 35

static void scroll_to_show(int idx, int visible, int *top) {
  if (idx < *top)
    *top = idx;
  if (idx >= *top + visible)
    *top = idx - visible + 1;
  if (*top < 0)
    *top = 0;
}

int pick_items(const char *section, const char *header_right,
               const char *title, const char *col_left, const char *col_right,
               const ui_pick_entry_t *entries, int count, int selected[],
               int allow_auto_single) {
  int i;
  for (i = 0; i < count; i++)
    selected[i] = 0;

  if (count == 0)
    return 0;
  if (count == 1 && allow_auto_single) {
    selected[0] = 1;
    return 1;
  }

  if (!pad_init()) {
    selected[0] = 1;
    return 1;
  }

  static const ui_key_hint_t keys[] = {
      {UI_KEY_DPAD, "Move"},
      {UI_KEY_CIRCLE, "Toggle"},
      {UI_KEY_CROSS, "Confirm"},
      {UI_KEY_TRIANGLE, "Back"},
  };

  float x = (float)GFX_SAFE_X;
  float w = (float)GFX_CONTENT_W;
  float list_y = 110.0f;
  float row_h = 28.0f;
  float row_step = 32.0f;
  float avail_h = (gfx_screen_h() - 78.0f) - list_y;
  int max_visible = (int)(avail_h / row_step);
  if (max_visible < 1)
    max_visible = 1;
  int visible = (count < max_visible) ? count : max_visible;

  int idx = 0;
  int top = 0;
  int prev_pressed = pad_snapshot();
  int hold_dir = 0;
  int hold_ms = 0;
  int dirty = 1;

  for (;;) {
    if (dirty) {
      int n_sel = 0;
      for (i = 0; i < count; i++)
        if (selected[i])
          n_sel++;
      scroll_to_show(idx, visible, &top);

      char sel_badge[40];
      snprintf(sel_badge, sizeof(sel_badge), "%d / %d selected", n_sel, count);

      gfx_begin_frame(-1);
      ui_draw_header(section, header_right, UI_TONE_ACCENT);
      ui_draw_title(title, UI_TONE_ACCENT, sel_badge,
                    n_sel > 0 ? UI_TONE_OK : UI_TONE_MUTED);

      /* Column labels */
      gfx_text(x + 42.0f, 92.0f, 0.85f, GFX_COL_DIM, col_left ? col_left : "");
      if (col_right && col_right[0] != '\0')
        gfx_text_right(x + w - 20.0f, 92.0f, 0.85f, GFX_COL_DIM, col_right);

      int has_scroll = (count > visible);
      float row_w = has_scroll ? (w - 12.0f) : w;

      int r;
      for (r = 0; r < visible; r++) {
        i = top + r;
        float y = list_y + (float)r * row_step;
        int is_cur = (i == idx);
        int is_sel = selected[i];

        gfx_col_t bg = (r % 2 == 0) ? GFX_COL_GLASS : GFX_COL_GLASS_ALT;
        gfx_col_t border = GFX_RGBA(95, 145, 225, 22);
        gfx_col_t stripe = GFX_COL_DIM;
        gfx_col_t text_col = GFX_COL_TEXT;

        if (is_cur) {
          bg = GFX_COL_SEL_BG;
          border = is_sel ? tone_border(UI_TONE_OK) : GFX_COL_BORDER_HI;
          stripe = is_sel ? GFX_COL_OK : GFX_COL_ACCENT;
        } else if (is_sel) {
          bg = GFX_COL_SEL_OK_BG;
          border = tone_border(UI_TONE_OK);
          stripe = GFX_COL_OK;
          text_col = GFX_COL_OK;
        }

        gfx_glass_panel(x, y, row_w, row_h, 7.0f, bg, border, stripe,
                        is_cur || is_sel);

        /* Checkbox circle icon */
        gfx_icon(is_sel ? GFX_ICON_CHECK_FULL : GFX_ICON_CHECK_EMPTY,
                 x + 12.0f, y + 5.0f, 18.0f,
                 is_sel ? GFX_COL_OK
                        : (is_cur ? GFX_COL_ACCENT : GFX_COL_DIM));

        float tx = x + 38.0f;
        if (entries[i].tag[0] != '\0') {
          float bw = gfx_badge(tx, y + 5.0f, 18.0f, entries[i].tag,
                               entries[i].tag_fg, entries[i].tag_col, 0.82f);
          tx += bw + 10.0f;
        }

        float meta_reserve = 14.0f;
        if (entries[i].meta[0] != '\0') {
          gfx_text_right(x + row_w - 14.0f, y + 8.0f, 0.92f,
                         is_cur ? GFX_COL_ACCENT : GFX_COL_MUTED,
                         entries[i].meta);
          meta_reserve = gfx_text_width(entries[i].meta, 0.92f) + 28.0f;
        }

        gfx_text_fit(tx, y + 8.0f, (x + row_w) - tx - meta_reserve, 0.98f,
                     text_col, entries[i].label);
      }

      /* Sleek vertical scrollbar track + thumb */
      if (has_scroll) {
        float sx = x + w - 6.0f;
        float sh = (float)visible * row_step - 4.0f;
        gfx_round_rect(sx, list_y, 5.0f, sh, 2.5f, GFX_COL_TRACK);
        float thumb_h = (sh * (float)visible) / (float)count;
        if (thumb_h < 22.0f)
          thumb_h = 22.0f;
        float max_travel = sh - thumb_h;
        float thumb_y =
            list_y + (max_travel * (float)top) / (float)(count - visible);
        gfx_round_rect(sx, thumb_y, 5.0f, thumb_h, 2.5f, GFX_COL_ACCENT);
      }

      /* Status / scroll hint line */
      float sy = gfx_screen_h() - 66.0f;
      if (has_scroll) {
        char st[56];
        snprintf(st, sizeof(st), "Showing %d-%d of %d", top + 1, top + visible,
                 count);
        gfx_text(x + 2.0f, sy, 0.88f, GFX_COL_MUTED, st);
        gfx_text_right(x + w - 2.0f, sy, 0.88f, GFX_COL_DIM,
                       "Hold Up / Down to scroll rapidly");
      } else {
        gfx_text(x + 2.0f, sy, 0.88f, GFX_COL_DIM,
                 "Tip: Press [X] directly to pick the highlighted row.");
      }

      ui_draw_footer_keys(keys, 4);
      gfx_end_frame();
      dirty = 0;
    }

    struct padButtonStatus pad;
    if (padRead(0, 0, &pad) != 0) {
      int pressed = (~pad.btns) & 0xFFFF;
      int newly = pressed & ~prev_pressed;
      prev_pressed = pressed;

      if (newly & PAD_UP) {
        idx = (idx + count - 1) % count;
        hold_dir = -1;
        hold_ms = 0;
        dirty = 1;
      } else if (newly & PAD_DOWN) {
        idx = (idx + 1) % count;
        hold_dir = 1;
        hold_ms = 0;
        dirty = 1;
      } else if (hold_dir == -1 && (pressed & PAD_UP)) {
        hold_ms += UI_POLL_MS;
        if (hold_ms >= UI_REPEAT_DELAY_MS) {
          idx = (idx + count - 1) % count;
          hold_ms -= UI_REPEAT_RATE_MS;
          dirty = 1;
        }
      } else if (hold_dir == 1 && (pressed & PAD_DOWN)) {
        hold_ms += UI_POLL_MS;
        if (hold_ms >= UI_REPEAT_DELAY_MS) {
          idx = (idx + 1) % count;
          hold_ms -= UI_REPEAT_RATE_MS;
          dirty = 1;
        }
      } else {
        hold_dir = 0;
        hold_ms = 0;
      }

      if (newly & PAD_CIRCLE) {
        selected[idx] = !selected[idx];
        dirty = 1;
      }
      if (newly & PAD_CROSS) {
        int n = 0;
        for (i = 0; i < count; i++)
          if (selected[i])
            n++;
        if (n == 0) {
          selected[idx] = 1;
          n = 1;
        }
        return n;
      }
      if (newly & PAD_TRIANGLE)
        return 0;
    }
    delay_ms(UI_POLL_MS);
  }
}

/* ===========================================================
 * Install Plan Review Screen
 * =========================================================== */

void ui_plan_render(const char *hdd_badge, const char *title, const char *badge,
                    ui_tone_t tone, const ui_plan_card_t *cards, int count,
                    int compact, const char *status_line, ui_tone_t status_tone,
                    const char *footer_msg) {
  gfx_begin_frame(-1);
  ui_draw_header("Install Plan", hdd_badge, UI_TONE_ACCENT);
  ui_draw_title(title, tone, badge, tone);

  float x = (float)GFX_SAFE_X;
  float w = (float)GFX_CONTENT_W;

  if (compact) {
    gfx_text(x + 16.0f, 92.0f, 0.85f, GFX_COL_DIM, "PARTITION");
    gfx_text(x + 250.0f, 92.0f, 0.85f, GFX_COL_DIM, "SIZE");
    gfx_text(x + 332.0f, 92.0f, 0.85f, GFX_COL_DIM, "TYPE");
    gfx_text(x + 408.0f, 92.0f, 0.85f, GFX_COL_DIM, "LAYOUT");

    float ry = 110.0f;
    float max_y = gfx_screen_h() - 94.0f;
    int i;
    for (i = 0; i < count && ry + 26.0f <= max_y; i++) {
      gfx_col_t bg = (i % 2 == 0) ? GFX_COL_GLASS : GFX_COL_GLASS_ALT;
      gfx_col_t st = cards[i].valid ? GFX_COL_ACCENT : GFX_COL_ERR;
      gfx_glass_panel(x, ry, w, 25.0f, 6.0f, bg, GFX_COL_BORDER, st, 1);

      if (!cards[i].valid) {
        gfx_badge(x + 12.0f, ry + 4.0f, 17.0f, "INVALID", GFX_COL_TEXT,
                  GFX_COL_ERR, 0.78f);
        gfx_text_fit(x + 86.0f, ry + 7.0f, w - 102.0f, 0.92f, GFX_COL_ERR,
                     cards[i].file_short);
      } else {
        gfx_text_fit(x + 14.0f, ry + 7.0f, 224.0f, 0.94f, GFX_COL_TEXT,
                     cards[i].partition);
        gfx_text(x + 250.0f, ry + 7.0f, 0.92f, GFX_COL_MUTED,
                 cards[i].size_str);
        gfx_col_t mcol = strcmp(cards[i].media, "CD") == 0
                             ? GFX_COL_PS_SQUARE
                             : (strcmp(cards[i].media, "DVD9") == 0
                                    ? GFX_COL_WARN
                                    : GFX_COL_ACCENT_DEEP);
        gfx_badge(x + 332.0f, ry + 4.0f, 17.0f, cards[i].media, GFX_COL_TEXT,
                  mcol, 0.8f);
        gfx_text_fit(x + 408.0f, ry + 7.0f, w - 420.0f, 0.9f,
                     cards[i].warning_dvd9 ? GFX_COL_WARN : GFX_COL_MUTED,
                     cards[i].warning_dvd9 ? "NO LAYER BREAK!"
                                           : cards[i].layout_str);
      }
      ry += 29.0f;
    }
  } else {
    float cy = 98.0f;
    int i;
    for (i = 0; i < count && i < 2; i++) {
      float ch = cards[i].warning_dvd9 ? 116.0f : 98.0f;
      gfx_col_t st = cards[i].valid ? GFX_COL_ACCENT : GFX_COL_ERR;
      gfx_glass_panel(x, cy, w, ch, 12.0f, GFX_COL_GLASS,
                      tone_border(cards[i].valid ? UI_TONE_ACCENT : UI_TONE_ERR),
                      st, 1);

      if (!cards[i].valid) {
        gfx_icon(GFX_ICON_ERR, x + 18.0f, cy + 28.0f, 34.0f, GFX_COL_ERR);
        gfx_text_shadow(x + 64.0f, cy + 26.0f, 1.15f, GFX_COL_ERR,
                        "Invalid ISO Image");
        gfx_text_fit(x + 64.0f, cy + 52.0f, w - 82.0f, 0.94f, GFX_COL_MUTED,
                     cards[i].file_short);
      } else {
        gfx_icon(GFX_ICON_DISC, x + 18.0f, cy + 18.0f, 34.0f, GFX_COL_ACCENT);
        gfx_text_shadow(x + 64.0f, cy + 14.0f, 1.18f, GFX_COL_TEXT,
                        cards[i].title[0] ? cards[i].title : "(untitled)");
        gfx_badge_right(x + w - 16.0f, cy + 14.0f, 20.0f, cards[i].media,
                        GFX_RGB(6, 16, 36), GFX_COL_ACCENT, 0.85f);

        gfx_text_fit(x + 64.0f, cy + 38.0f, w - 82.0f, 0.9f, GFX_COL_MUTED,
                     cards[i].file_short);

        gfx_line(x + 18.0f, cy + 58.0f, x + w - 18.0f, cy + 58.0f,
                 GFX_COL_BORDER);
        gfx_text(x + 20.0f, cy + 68.0f, 0.92f, GFX_COL_ACCENT,
                 cards[i].partition);
        gfx_text_right(x + w - 18.0f, cy + 68.0f, 0.92f, GFX_COL_TEXT,
                       cards[i].layout_str);

        if (cards[i].warning_dvd9) {
          gfx_text(x + 20.0f, cy + 92.0f, 0.9f, GFX_COL_WARN,
                   "WARNING: DVD9-sized image but layer-1 break not found.");
        }
      }
      cy += ch + 12.0f;
    }
  }

  if (status_line && status_line[0] != '\0') {
    float sy = gfx_screen_h() - 78.0f;
    gfx_glass_panel(x, sy, w, 24.0f, 6.0f, GFX_COL_GLASS_BAR,
                    tone_border(status_tone), tone_main(status_tone), 1);
    gfx_text_fit(x + 14.0f, sy + 6.0f, w - 28.0f, 0.9f, tone_main(status_tone),
                 status_line);
  }

  ui_draw_footer_msg(footer_msg ? footer_msg
                                : "Press any button to return to the main menu");
  gfx_end_frame();
}

/* ===========================================================
 * Confirmation + Live Draining Countdown
 * =========================================================== */

int ui_confirm_countdown(const char *section, const char *hdd_badge,
                         const char *title, const char *badge_text,
                         ui_tone_t tone, const char *card_lines[],
                         int line_count, const char *note, int seconds) {
  static const ui_key_hint_t keys[] = {
      {UI_KEY_TRIANGLE, "Cancel before writing begins"},
  };

  gfx_col_t accent = tone_main(tone);
  gfx_col_t deep = tone_deep(tone);

  float x = (float)GFX_SAFE_X;
  float w = (float)GFX_CONTENT_W;
  float card_h = 34.0f + (float)line_count * 24.0f + (note ? 28.0f : 12.0f);
  float card_y = 96.0f;
  float bar_y = card_y + card_h + 18.0f;

  int has_pad = pad_init();
  int prev_pressed = has_pad ? pad_snapshot() : 0;
  int ticks = seconds * (1000 / UI_POLL_MS);
  int total_ticks = ticks;

  for (;;) {
    if (ticks <= 0)
      break;
    int secs_left = (ticks + (1000 / UI_POLL_MS) - 1) / (1000 / UI_POLL_MS);
    int pct = (total_ticks > 0) ? (ticks * 100) / total_ticks : 0;

    gfx_begin_frame(-1);
    ui_draw_header(section, hdd_badge, UI_TONE_ACCENT);
    ui_draw_title(title, tone, badge_text, tone);

    gfx_glass_panel(x, card_y, w, card_h, 13.0f, GFX_COL_GLASS,
                    tone_border(tone), accent, 1);
    gfx_icon((tone == UI_TONE_ERR) ? GFX_ICON_WARN : GFX_ICON_DISC,
             x + 20.0f, card_y + 18.0f, 32.0f, accent);

    int i;
    for (i = 0; i < line_count; i++) {
      gfx_text_fit(x + 64.0f, card_y + 20.0f + (float)i * 24.0f, w - 84.0f,
                   i == 0 ? 1.08f : 0.96f,
                   i == 0 ? GFX_COL_TEXT : GFX_COL_MUTED, card_lines[i]);
    }
    if (note && note[0] != '\0') {
      gfx_line(x + 20.0f, card_y + card_h - 32.0f, x + w - 20.0f,
               card_y + card_h - 32.0f, GFX_COL_BORDER);
      gfx_text_fit(x + 22.0f, card_y + card_h - 22.0f, w - 44.0f, 0.88f,
                   GFX_COL_DIM, note);
    }

    /* Countdown panel */
    gfx_glass_panel(x, bar_y, w, 78.0f, 13.0f, GFX_COL_GLASS,
                    tone_border(tone), accent, 0);
    char sec_lbl[32];
    snprintf(sec_lbl, sizeof(sec_lbl), "%ds", secs_left);
    gfx_text(x + 22.0f, bar_y + 14.0f, 1.08f, accent,
             has_pad ? "Starting automatically in..."
                     : "Starting (no controller to cancel)...");
    gfx_text_right(x + w - 22.0f, bar_y + 8.0f, 1.65f, accent, sec_lbl);
    gfx_progress_bar(x + 22.0f, bar_y + 44.0f, w - 44.0f, 16.0f, pct, deep,
                     accent, GFX_COL_TRACK);

    ui_draw_footer_keys(keys, 1);
    gfx_end_frame();

    if (has_pad) {
      struct padButtonStatus pad;
      if (padRead(0, 0, &pad) != 0) {
        int pressed = (~pad.btns) & 0xFFFF;
        int newly = pressed & ~prev_pressed;
        prev_pressed = pressed;
        if (newly & PAD_TRIANGLE)
          return 0;
      }
    }
    delay_ms(UI_POLL_MS);
    ticks--;
  }

  return 1;
}

/* ===========================================================
 * Install Prep Stepper
 * =========================================================== */

void ui_prep_render(const char *section, const char *part_name,
                    const ui_prep_step_t *steps, int step_count) {
  gfx_begin_frame(-1);
  ui_draw_header(section, part_name, UI_TONE_ACCENT);
  ui_draw_title("Preparing Partition...", UI_TONE_ACCENT, "WORKING",
                UI_TONE_ACCENT);

  float x = (float)GFX_SAFE_X;
  float w = (float)GFX_CONTENT_W;
  float y = 100.0f;

  gfx_glass_panel(x, y, w, (float)step_count * 34.0f + 24.0f, 13.0f,
                  GFX_COL_GLASS, GFX_COL_BORDER, GFX_COL_ACCENT, 1);

  int i;
  for (i = 0; i < step_count; i++) {
    float ry = y + 14.0f + (float)i * 34.0f;
    gfx_round_rect(x + 16.0f, ry, w - 32.0f, 28.0f, 7.0f,
                   (i % 2 == 0) ? GFX_RGBA(12, 26, 54, 92)
                                : GFX_RGBA(9, 20, 44, 80));
    gfx_text_fit(x + 28.0f, ry + 8.0f, w - 134.0f, 0.96f, GFX_COL_TEXT,
                 steps[i].label);
    gfx_badge_right(x + w - 24.0f, ry + 5.0f, 18.0f, steps[i].status,
                    tone_badge_fg(steps[i].tone), tone_main(steps[i].tone),
                    0.82f);
  }

  ui_draw_footer_msg("Please wait - creating and formatting HDD partition...");
  gfx_end_frame();
}

/* ===========================================================
 * Live Streaming Progress Dashboard
 * =========================================================== */

static void draw_step_pill(float x, float y, float w, const char *label,
                           int st) {
  ui_tone_t tone = (st > 0) ? UI_TONE_OK : (st < 0 ? UI_TONE_ERR : UI_TONE_MUTED);
  const char *st_txt = (st > 0) ? "OK" : (st < 0 ? "FAIL" : "...");
  gfx_round_rect(x, y, w, 24.0f, 12.0f,
                 (st > 0) ? GFX_RGBA(16, 68, 52, 108)
                          : (st < 0 ? GFX_RGBA(78, 22, 32, 108)
                                    : GFX_RGBA(14, 28, 56, 98)));
  gfx_round_border(x, y, w, 24.0f, 12.0f, tone_border(tone));
  gfx_text(x + 12.0f, y + 6.0f, 0.86f, GFX_COL_TEXT, label);
  gfx_text_right(x + w - 12.0f, y + 6.0f, 0.86f, tone_main(tone), st_txt);
}

static void draw_stat_card(float x, float y, float w, float h,
                           const char *label, const char *value,
                           gfx_col_t val_col) {
  gfx_glass_panel(x, y, w, h, 10.0f, GFX_COL_GLASS, GFX_COL_BORDER,
                  GFX_COL_ACCENT, 0);
  gfx_text(x + 12.0f, y + 10.0f, 0.8f, GFX_COL_DIM, label);
  gfx_text_fit(x + 12.0f, y + 29.0f, w - 22.0f, 1.08f, val_col, value);
}

void ui_stream_render(const ui_stream_view_t *v) {
  static const ui_key_hint_t keys[] = {
      {UI_KEY_TRIANGLE, "Cancel & remove partial game"},
  };

  gfx_begin_frame(-1);
  ui_draw_header("Installing Game", v->partition_name, UI_TONE_ACCENT);
  ui_draw_title(v->title && v->title[0] ? v->title : v->partition_name,
                UI_TONE_ACCENT, v->media, UI_TONE_ACCENT);

  float x = (float)GFX_SAFE_X;
  float w = (float)GFX_CONTENT_W;

  /* Source info bar */
  char short_src[64];
  ui_short_path(v->iso_path, short_src, sizeof(short_src));
  gfx_glass_panel(x, 88.0f, w, 40.0f, 10.0f, GFX_COL_GLASS, GFX_COL_BORDER,
                  GFX_COL_ACCENT, 1);
  gfx_icon(GFX_ICON_DISC, x + 16.0f, 97.0f, 22.0f, GFX_COL_ACCENT);
  gfx_text_fit(x + 46.0f, 101.0f, w - 160.0f, 0.96f, GFX_COL_TEXT, short_src);
  char est_s[32];
  snprintf(est_s, sizeof(est_s), "~%u min est.", (v->total_mb + 59U) / 60U);
  gfx_text_right(x + w - 14.0f, 101.0f, 0.88f, GFX_COL_MUTED, est_s);

  /* 3-stage pipeline strip */
  float sw = (w - 20.0f) / 3.0f;
  char src_lbl[24];
  if (v->iso_parts > 1)
    snprintf(src_lbl, sizeof(src_lbl), "Source (%dp)", v->iso_parts);
  else
    snprintf(src_lbl, sizeof(src_lbl), "Source ISO");
  draw_step_pill(x, 138.0f, sw, "Mount HDD", v->mount_st);
  draw_step_pill(x + sw + 10.0f, 138.0f, sw, "HDL Stream", v->open_st);
  draw_step_pill(x + (sw + 10.0f) * 2.0f, 138.0f, sw, src_lbl, v->iso_st);

  /* Main transfer hero progress glass card */
  ui_tone_t ptone = v->status_tone;
  if (v->pct >= 100 && ptone == UI_TONE_ACCENT)
    ptone = UI_TONE_OK;
  gfx_col_t fill_r = tone_main(ptone);
  gfx_col_t fill_l = tone_deep(ptone);

  float py = 172.0f;
  gfx_glass_panel(x, py, w, 104.0f, 13.0f, GFX_COL_GLASS, tone_border(ptone),
                  fill_r, 1);
  gfx_text(x + 20.0f, py + 15.0f, 0.92f, GFX_COL_MUTED, "TRANSFER PROGRESS");

  char pct_s[16];
  snprintf(pct_s, sizeof(pct_s), "%d%%", v->pct);
  gfx_text_right(x + w - 20.0f, py + 8.0f, 2.05f, fill_r, pct_s);

  gfx_progress_bar(x + 20.0f, py + 44.0f, w - 40.0f, 22.0f, v->pct, fill_l,
                   fill_r, GFX_COL_TRACK);

  gfx_text_fit(
      x + 20.0f, py + 76.0f, w - 40.0f, 0.92f,
      (v->status_msg && v->status_msg[0]) ? fill_r : GFX_COL_DIM,
      (v->status_msg && v->status_msg[0])
          ? v->status_msg
          : "Keep the PS2 powered on and USB stick connected during copy.");

  /* 4 sleek stat glass mini-cards */
  float gap = 8.0f;
  float mc_w = (w - gap * 3.0f) * 0.25f;
  float mc_y = 288.0f;
  float mc_h = 56.0f;

  char done_s[24], tot_s[24], xfer_s[56];
  ui_fmt_size(v->written_mb, done_s, sizeof(done_s));
  ui_fmt_size(v->total_mb, tot_s, sizeof(tot_s));
  snprintf(xfer_s, sizeof(xfer_s), "%s / %s", done_s, tot_s);

  draw_stat_card(x, mc_y, mc_w, mc_h, "TRANSFERRED", xfer_s, GFX_COL_TEXT);
  draw_stat_card(x + (mc_w + gap), mc_y, mc_w, mc_h, "SPEED",
                 v->speed_str ? v->speed_str : "-- MB/s", GFX_COL_ACCENT);
  draw_stat_card(x + (mc_w + gap) * 2.0f, mc_y, mc_w, mc_h, "ELAPSED",
                 v->elapsed_str ? v->elapsed_str : "0:00", GFX_COL_TEXT);
  draw_stat_card(x + (mc_w + gap) * 3.0f, mc_y, mc_w, mc_h, "ETA",
                 v->eta_str ? v->eta_str : "--:--", GFX_COL_OK);

  ui_draw_footer_keys(keys, 1);
  gfx_end_frame();
}

/* ===========================================================
 * Delete Progress & Summary
 * =========================================================== */

void ui_delete_render(const char *section, const char *hdd_badge,
                      const char *title, const char *badge, ui_tone_t tone,
                      const ui_del_row_t *rows, int row_count,
                      const char *summary_line) {
  gfx_begin_frame(-1);
  ui_draw_header(section, hdd_badge, UI_TONE_ACCENT);
  ui_draw_title(title, tone, badge, tone);

  float x = (float)GFX_SAFE_X;
  float w = (float)GFX_CONTENT_W;
  float ry = 96.0f;
  float max_y = gfx_screen_h() - 94.0f;

  int i;
  for (i = 0; i < row_count && ry + 26.0f <= max_y; i++) {
    gfx_col_t bg = (i % 2 == 0) ? GFX_COL_GLASS : GFX_COL_GLASS_ALT;
    gfx_glass_panel(x, ry, w, 25.0f, 6.0f, bg, GFX_COL_BORDER,
                    tone_main(rows[i].tone), 1);
    gfx_text_fit(x + 14.0f, ry + 7.0f, w - 130.0f, 0.94f, GFX_COL_TEXT,
                 rows[i].name);
    gfx_badge_right(x + w - 10.0f, ry + 4.0f, 17.0f, rows[i].status,
                    tone_badge_fg(rows[i].tone), tone_main(rows[i].tone),
                    0.8f);
    ry += 29.0f;
  }

  if (summary_line && summary_line[0] != '\0') {
    float sy = gfx_screen_h() - 78.0f;
    gfx_glass_panel(x, sy, w, 24.0f, 6.0f, GFX_COL_GLASS_BAR,
                    tone_border(tone), tone_main(tone), 1);
    gfx_text_fit(x + 14.0f, sy + 6.0f, w - 28.0f, 0.92f, GFX_COL_TEXT,
                 summary_line);
  }

  ui_draw_footer_msg(
      summary_line ? "Press any button to return to the main menu"
                   : "Please wait - removing selected games from HDD...");
  gfx_end_frame();
}
