#include <debug.h>
#include <delaythread.h>
#include <kernel.h>
#include <libpad.h>
#include <stdio.h>
#include <string.h>

#include "ui.h"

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
  /* Keep leading folder/prefix and trailing filename/disc tag. */
  size_t head = (max_len - 3) / 3;
  size_t tail = max_len - 3 - head;
  memcpy(out, src, head);
  memcpy(out + head, "...", 3);
  memcpy(out + head + 3, src + (len - tail), tail);
  out[max_len] = '\0';
}

/* ===========================================================
 * Theme and layout helpers (debug.h, centered 80x27 safe grid)
 * =========================================================== */

void ui_fg(uint32_t color) {
  scr_setbgcolor(UI_COL_BG);
  scr_setfontcolor(color);
}

void ui_clear(void) {
  int y;
  scr_setbgcolor(UI_COL_BG);
  scr_setfontcolor(UI_COL_TEXT);
  for (y = 0; y < 28; y++)
    scr_clearline(y);
  scr_setXY(UI_LEFT_COL, UI_BODY_ROW);
}

void ui_theme_init(void) {
  init_scr();
  /* Give the GS and TV video mode a moment to settle before clearing. */
  delay_ms(100);
  scr_setCursor(0);
  ui_clear();
}

void ui_clear_row(int y) {
  scr_setbgcolor(UI_COL_BG);
  scr_clearline(y);
  scr_setXY(UI_LEFT_COL, y);
}

static void draw_padded_segment(const char *text, size_t max_w, uint32_t fg,
                                uint32_t bg) {
  char buf[UI_CONTENT_W + 1];
  if (max_w > UI_CONTENT_W)
    max_w = UI_CONTENT_W;
  size_t len = text ? strlen(text) : 0;
  if (len > max_w)
    len = max_w;
  memset(buf, ' ', max_w);
  if (len > 0)
    memcpy(buf, text, len);
  buf[max_w] = '\0';
  scr_setbgcolor(bg);
  scr_setfontcolor(fg);
  scr_printf("%s", buf);
}

void ui_draw_bar_row(int y, const char *text, uint32_t fg, uint32_t bg) {
  scr_setbgcolor(UI_COL_BG);
  scr_clearline(y);
  scr_setXY(UI_LEFT_COL, y);
  draw_padded_segment(text, UI_CONTENT_W, fg, bg);
  scr_setbgcolor(UI_COL_BG);
}

static void draw_split_inner(size_t total_w, const char *left, uint32_t left_fg,
                             const char *right, uint32_t right_fg, uint32_t bg,
                             int pad) {
  if (pad < 0)
    pad = 0;
  size_t upad = (size_t)pad;
  if (upad * 2 >= total_w)
    upad = 0;
  size_t inner_w = total_w - (upad * 2);

  size_t llen = left ? strlen(left) : 0;
  size_t rlen = right ? strlen(right) : 0;
  if (rlen > inner_w)
    rlen = inner_w;
  if (rlen > 0) {
    size_t max_left = (inner_w > rlen + 2) ? (inner_w - rlen - 2) : 0;
    if (llen > max_left)
      llen = max_left;
  } else if (llen > inner_w) {
    llen = inner_w;
  }

  size_t gap = inner_w - llen - rlen;
  char buf[UI_CONTENT_W + 1];

  if (upad > 0) {
    memset(buf, ' ', upad);
    buf[upad] = '\0';
    scr_setbgcolor(bg);
    scr_setfontcolor(bg);
    scr_printf("%s", buf);
  }
  if (llen > 0) {
    memcpy(buf, left, llen);
    buf[llen] = '\0';
    scr_setbgcolor(bg);
    scr_setfontcolor(left_fg);
    scr_printf("%s", buf);
  }
  if (gap > 0) {
    memset(buf, ' ', gap);
    buf[gap] = '\0';
    scr_setbgcolor(bg);
    scr_setfontcolor(bg);
    scr_printf("%s", buf);
  }
  if (rlen > 0) {
    memcpy(buf, right, rlen);
    buf[rlen] = '\0';
    scr_setbgcolor(bg);
    scr_setfontcolor(right_fg);
    scr_printf("%s", buf);
  }
  if (upad > 0) {
    memset(buf, ' ', upad);
    buf[upad] = '\0';
    scr_setbgcolor(bg);
    scr_setfontcolor(bg);
    scr_printf("%s", buf);
  }
}

void ui_draw_split_row(int y, const char *left, uint32_t left_fg,
                       const char *right, uint32_t right_fg, uint32_t bg,
                       int pad) {
  scr_setbgcolor(UI_COL_BG);
  scr_clearline(y);
  scr_setXY(UI_LEFT_COL, y);
  draw_split_inner(UI_CONTENT_W, left, left_fg, right, right_fg, bg, pad);
  scr_setbgcolor(UI_COL_BG);
}

void ui_draw_card_blank(int y, uint32_t bar_col, uint32_t bg) {
  ui_draw_card_row(y, bar_col, "", bg, bg);
}

void ui_draw_card_row(int y, uint32_t bar_col, const char *text, uint32_t fg,
                      uint32_t bg) {
  scr_setbgcolor(UI_COL_BG);
  scr_clearline(y);
  scr_setXY(UI_LEFT_COL, y);
  scr_setbgcolor(bar_col);
  scr_setfontcolor(bar_col);
  scr_printf(" ");
  draw_padded_segment(text, UI_CONTENT_W - 1, fg, bg);
  scr_setbgcolor(UI_COL_BG);
}

void ui_draw_card_split_row(int y, uint32_t bar_col, const char *left,
                            uint32_t left_fg, const char *right,
                            uint32_t right_fg, uint32_t bg, int pad) {
  scr_setbgcolor(UI_COL_BG);
  scr_clearline(y);
  scr_setXY(UI_LEFT_COL, y);
  scr_setbgcolor(bar_col);
  scr_setfontcolor(bar_col);
  scr_printf(" ");
  draw_split_inner(UI_CONTENT_W - 1, left, left_fg, right, right_fg, bg, pad);
  scr_setbgcolor(UI_COL_BG);
}

void ui_draw_status_card(int y, uint32_t accent, const char *heading,
                         const char *line1, const char *line2) {
  ui_draw_card_blank(y, accent, UI_COL_CARD);
  ui_draw_card_row(y + 1, accent, heading ? heading : "", accent, UI_COL_CARD);
  ui_draw_card_row(y + 2, accent, line1 ? line1 : "", UI_COL_TEXT, UI_COL_CARD);
  ui_draw_card_row(y + 3, accent, line2 ? line2 : "", UI_COL_MUTED,
                   UI_COL_CARD);
  ui_draw_card_blank(y + 4, accent, UI_COL_CARD);
}

void ui_draw_rule(int y, uint32_t color) {
  char line[UI_CONTENT_W + 1];
  memset(line, '-', UI_CONTENT_W);
  line[UI_CONTENT_W] = '\0';
  scr_setbgcolor(UI_COL_BG);
  scr_clearline(y);
  scr_setfontcolor(color);
  scr_setXY(UI_LEFT_COL, y);
  scr_printf("%s", line);
}

void ui_draw_header(const char *section, const char *right) {
  scr_setbgcolor(UI_COL_BG);
  scr_clearline(UI_HEADER_ROW);
  scr_setXY(UI_LEFT_COL, UI_HEADER_ROW);

  /* Crisp left cyan corner accent + brand identity */
  scr_setbgcolor(UI_COL_ACCENT);
  scr_setfontcolor(UI_COL_ACCENT);
  scr_printf(" ");

  const char *brand = " ps2-usbhdl";
  size_t used = 1 + strlen(brand);
  scr_setbgcolor(UI_COL_BAR_BG);
  scr_setfontcolor(UI_COL_ACCENT);
  scr_printf("%s", brand);

  size_t rlen = right ? strlen(right) : 0;
  if (rlen > 24)
    rlen = 24;
  size_t rslot = (rlen > 0) ? (rlen + 2) : 0; /* 1 right pad + 1 min gap */

  size_t avail = (UI_CONTENT_W > used + rslot) ? (UI_CONTENT_W - used - rslot)
                                               : 0;
  if (section && section[0] != '\0' && avail > 6) {
    const char *sep = "  /  ";
    size_t slen = strlen(sep);
    size_t tlen = strlen(section);
    if (tlen > avail - slen)
      tlen = avail - slen;

    char sec_buf[UI_CONTENT_W + 1];
    memcpy(sec_buf, section, tlen);
    sec_buf[tlen] = '\0';

    scr_setfontcolor(UI_COL_DIM);
    scr_printf("%s", sep);
    scr_setfontcolor(UI_COL_TEXT);
    scr_printf("%s", sec_buf);
    used += slen + tlen;
  }

  size_t target_right_end = UI_CONTENT_W - (rlen > 0 ? (rlen + 1) : 0);
  if (target_right_end > used) {
    char pad_buf[UI_CONTENT_W + 1];
    size_t gap = target_right_end - used;
    memset(pad_buf, ' ', gap);
    pad_buf[gap] = '\0';
    scr_setfontcolor(UI_COL_BAR_BG);
    scr_printf("%s", pad_buf);
  }

  if (rlen > 0) {
    char rbuf[32];
    memcpy(rbuf, right, rlen);
    rbuf[rlen] = '\0';
    scr_setfontcolor(UI_COL_MUTED);
    scr_printf("%s ", rbuf);
  }

  scr_setbgcolor(UI_COL_BG);
}

void ui_draw_title(int y, const char *title, uint32_t color) {
  ui_draw_split_row(y, title ? title : "", color, "", UI_COL_BG, UI_COL_BG, 0);
}

void ui_draw_title_badge(int y, const char *title, uint32_t title_col,
                         const char *badge, uint32_t badge_fg,
                         uint32_t badge_bg) {
  scr_setbgcolor(UI_COL_BG);
  scr_clearline(y);
  scr_setXY(UI_LEFT_COL, y);

  size_t blen = (badge && badge[0] != '\0') ? (strlen(badge) + 2) : 0;
  if (blen > 28)
    blen = 28;
  size_t max_tlen =
      (blen > 0 && UI_CONTENT_W > blen + 2) ? (UI_CONTENT_W - blen - 2)
                                            : UI_CONTENT_W;
  size_t tlen = title ? strlen(title) : 0;
  if (tlen > max_tlen)
    tlen = max_tlen;

  char buf[UI_CONTENT_W + 1];
  if (tlen > 0) {
    memcpy(buf, title, tlen);
    buf[tlen] = '\0';
    scr_setbgcolor(UI_COL_BG);
    scr_setfontcolor(title_col);
    scr_printf("%s", buf);
  }

  if (blen > 0) {
    size_t gap = UI_CONTENT_W - tlen - blen;
    if (gap > 0) {
      memset(buf, ' ', gap);
      buf[gap] = '\0';
      scr_setbgcolor(UI_COL_BG);
      scr_setfontcolor(UI_COL_BG);
      scr_printf("%s", buf);
    }
    size_t raw_blen = blen - 2;
    buf[0] = ' ';
    memcpy(buf + 1, badge, raw_blen);
    buf[1 + raw_blen] = ' ';
    buf[blen] = '\0';
    scr_setbgcolor(badge_bg);
    scr_setfontcolor(badge_fg);
    scr_printf("%s", buf);
  }

  scr_setbgcolor(UI_COL_BG);
}

void ui_draw_footer(const char *hint) {
  scr_setbgcolor(UI_COL_BG);
  scr_clearline(UI_FOOTER_ROW);
  scr_setXY(UI_LEFT_COL, UI_FOOTER_ROW);
  char line[UI_CONTENT_W + 1];
  snprintf(line, sizeof(line), "  %.68s", hint ? hint : "");
  draw_padded_segment(line, UI_CONTENT_W, UI_COL_MUTED, UI_COL_BAR_BG);
  scr_setbgcolor(UI_COL_BG);
}

void ui_draw_footer_keys(const ui_key_hint_t *keys, int count) {
  scr_setbgcolor(UI_COL_BG);
  scr_clearline(UI_FOOTER_ROW);
  scr_setXY(UI_LEFT_COL, UI_FOOTER_ROW);

  size_t used = 0;
  scr_setbgcolor(UI_COL_BAR_BG);
  scr_setfontcolor(UI_COL_BAR_BG);
  scr_printf("  ");
  used += 2;

  int i;
  for (i = 0; i < count; i++) {
    size_t klen = strlen(keys[i].key);
    size_t llen = strlen(keys[i].label);
    size_t seg_w = (klen + 2) + 1 + llen;
    size_t sep_w = (i + 1 < count) ? 3 : 0;
    if (used + seg_w > UI_CONTENT_W)
      break;

    scr_setbgcolor(keys[i].key_bg);
    scr_setfontcolor(UI_COL_KEY_TEXT);
    scr_printf(" %s ", keys[i].key);

    scr_setbgcolor(UI_COL_BAR_BG);
    scr_setfontcolor(UI_COL_TEXT);
    scr_printf(" %s", keys[i].label);
    used += seg_w;

    if (sep_w > 0 && used + sep_w <= UI_CONTENT_W) {
      scr_setbgcolor(UI_COL_BAR_BG);
      scr_setfontcolor(UI_COL_BAR_BG);
      scr_printf("   ");
      used += sep_w;
    }
  }

  if (used < UI_CONTENT_W) {
    char pad[UI_CONTENT_W + 1];
    size_t rem = UI_CONTENT_W - used;
    memset(pad, ' ', rem);
    pad[rem] = '\0';
    scr_setbgcolor(UI_COL_BAR_BG);
    scr_setfontcolor(UI_COL_BAR_BG);
    scr_printf("%s", pad);
  }
  scr_setbgcolor(UI_COL_BG);
}

void ui_draw_progress_bar(int x, int y, int width, int pct, uint32_t fill_col,
                          uint32_t track_col) {
  if (width <= 0)
    return;
  if (width > UI_CONTENT_W)
    width = UI_CONTENT_W;
  if (pct < 0)
    pct = 0;
  if (pct > 100)
    pct = 100;

  int filled = (pct * width) / 100;
  if (pct > 0 && filled == 0)
    filled = 1;
  if (filled > width)
    filled = width;

  char buf[UI_CONTENT_W + 1];
  scr_setXY(x, y);
  if (filled > 0) {
    memset(buf, ' ', (size_t)filled);
    buf[filled] = '\0';
    scr_setbgcolor(fill_col);
    scr_setfontcolor(fill_col);
    scr_printf("%s", buf);
  }
  int rest = width - filled;
  if (rest > 0) {
    memset(buf, ' ', (size_t)rest);
    buf[rest] = '\0';
    scr_setbgcolor(track_col);
    scr_setfontcolor(track_col);
    scr_printf("%s", buf);
  }
  scr_setbgcolor(UI_COL_BG);
}

/* ===========================================================
 * Timing and controller input
 * =========================================================== */

void delay_ms(int ms) { DelayThread(ms * 1000); }

/* Pad state buffer. libpad requires 256 bytes, 64-byte aligned. */
static char pad_buf[256] __attribute__((aligned(64)));
static int pad_inited = 0;

int pad_init(void) {
  if (pad_inited)
    return 1;

  padInit(0);
  if (padPortOpen(0, 0, pad_buf) == 0)
    return 0;

  int retries = 30; /* ~3 seconds at 100 ms each */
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

/* Snapshot currently-held buttons. Returns the active-high bitmask
 * (0 if the pad isn't readable yet within ~100 ms). */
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
    delay_ms(50);
  }
}

/* ===========================================================
 * Menus and interactive prompts
 * =========================================================== */

int pick_mode(int start_y) {
  if (!pad_init())
    return -1;

  static const char *labels[] = {
      "Install games from USB",
      "Manage installed games",
      "Exit",
  };
  static const char *tags[] = {
      "USB -> HDD",
      "HDD LIST",
      "RETURN",
  };
  static const char *descs[] = {
      "Scan /, /DVD/, /CD/ for FAT32, exFAT, split & DVD9 ISOs",
      "Browse installed HDL titles with sizes and remove games",
      "Exit safely back to uLaunchELF or system browser",
  };
  enum { COUNT = 3 };

  static const ui_key_hint_t footer_keys[] = {
      {"D-PAD", "Move", UI_COL_KEY_NEUTRAL},
      {"X", "Select", UI_COL_KEY_CROSS},
      {"/\\", "Exit", UI_COL_KEY_TRI},
  };

  int idx = 0;
  int prev_pressed = pad_snapshot();
  int dirty = 1;

  ui_clear_row(UI_STATUS_ROW);
  ui_fg(UI_COL_DIM);
  scr_printf("Tip: Plug in a FAT32 or exFAT USB drive before installing.");
  ui_draw_footer_keys(footer_keys, 3);

  for (;;) {
    if (dirty) {
      int i;
      for (i = 0; i < COUNT; i++) {
        int y = start_y + (i * 3);
        int active = (i == idx);
        uint32_t bg = active ? UI_COL_SEL_BG : UI_COL_CARD;
        uint32_t stripe = active ? UI_COL_ACCENT : UI_COL_RULE;
        uint32_t title_fg = UI_COL_TEXT;
        uint32_t desc_fg = active ? UI_COL_ACCENT : UI_COL_MUTED;
        uint32_t tag_fg = active ? UI_COL_ACCENT : UI_COL_DIM;

        ui_draw_card_split_row(y, stripe, labels[i], title_fg,
                               active ? tags[i] : "", tag_fg, bg, 2);
        ui_draw_card_split_row(y + 1, stripe, descs[i], desc_fg, "", desc_fg,
                               bg, 2);
      }
      ui_fg(UI_COL_TEXT);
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
        return idx == 2 ? -1 : idx; /* 0=install, 1=manage, 2=exit */
      if (newly & PAD_TRIANGLE)
        return -1;
    }
    delay_ms(50);
  }
}

int confirm_replace(const char *partition_name) {
  if (!pad_init())
    return 0; /* no controller: never overwrite silently */

  ui_clear();
  ui_draw_header("Replace Existing", "Confirmation");
  ui_draw_title_badge(UI_TITLE_ROW, "Game Already Installed", UI_COL_WARN,
                      "ACTION NEEDED", UI_COL_BG, UI_COL_WARN);

  char line1[UI_CONTENT_W + 1];
  snprintf(line1, sizeof(line1), "  Partition:  %.48s",
           partition_name ? partition_name : "(unknown)");
  ui_draw_status_card(
      UI_BODY_ROW + 1, UI_COL_WARN, "  EXISTING HDL PARTITION FOUND", line1,
      "  Replacing deletes the old copy before writing the new ISO.");

  ui_draw_card_row(UI_BODY_ROW + 8, UI_COL_WARN,
                   "  [X]  Yes, replace the existing game", UI_COL_WARN,
                   UI_COL_CARD);
  ui_draw_card_row(UI_BODY_ROW + 10, UI_COL_OK,
                   "  [O]  No, keep the existing game", UI_COL_OK, UI_COL_CARD);

  static const ui_key_hint_t keys[] = {
      {"X", "Replace", UI_COL_KEY_CROSS},
      {"O", "Keep", UI_COL_KEY_CIRCLE},
      {"/\\", "Keep", UI_COL_KEY_TRI},
  };
  ui_draw_footer_keys(keys, 3);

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
    delay_ms(50);
  }
}

/* Auto-repeat timings and polling interval for pick_items(). */
#define UI_REPEAT_DELAY_MS 400
#define UI_REPEAT_RATE_MS 150
#define UI_POLL_MS 50

/* Cancel edge-detector state shared by ui_cancel_reset / ui_poll_cancel. */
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

int countdown_or_cancel(int seconds, int danger) {
  int y = scr_getY();
  uint32_t bar_col = danger ? UI_COL_ERR : UI_COL_WARN;

  if (!pad_init()) {
    int s;
    for (s = seconds; s > 0; s--) {
      char left[48];
      snprintf(left, sizeof(left), "Starting in %2ds  (no controller)", s);
      ui_draw_split_row(y, left, bar_col, "Cannot cancel", UI_COL_MUTED,
                        UI_COL_BG, 0);
      int pct = seconds > 0 ? (s * 100) / seconds : 0;
      ui_draw_progress_bar(UI_LEFT_COL, y + 1, UI_CONTENT_W, pct, bar_col,
                           UI_COL_TRACK);
      delay_ms(1000);
    }
    ui_clear_row(y);
    ui_clear_row(y + 1);
    scr_setXY(UI_LEFT_COL, y + 1);
    ui_fg(UI_COL_TEXT);
    return 1;
  }

  int prev_pressed = pad_snapshot();
  int ticks = seconds * (1000 / UI_POLL_MS);
  int total_ticks = ticks;
  int shown_sec = -1;
  int shown_fill = -1;

  for (;;) {
    if (ticks <= 0)
      break;
    int secs_left = (ticks + (1000 / UI_POLL_MS) - 1) / (1000 / UI_POLL_MS);
    int pct = total_ticks > 0 ? (ticks * 100) / total_ticks : 0;
    int fill = (pct * UI_CONTENT_W) / 100;

    if (secs_left != shown_sec) {
      char left[48];
      snprintf(left, sizeof(left), "Starting in %2ds...", secs_left);
      ui_draw_split_row(y, left, bar_col, "Press [/\\] to cancel", UI_COL_MUTED,
                        UI_COL_BG, 0);
      shown_sec = secs_left;
    }
    if (fill != shown_fill) {
      ui_draw_progress_bar(UI_LEFT_COL, y + 1, UI_CONTENT_W, pct, bar_col,
                           UI_COL_TRACK);
      shown_fill = fill;
    }

    struct padButtonStatus pad;
    if (padRead(0, 0, &pad) != 0) {
      int pressed = (~pad.btns) & 0xFFFF;
      int newly = pressed & ~prev_pressed;
      prev_pressed = pressed;
      if (newly & PAD_TRIANGLE) {
        ui_draw_split_row(y, "Cancelled by user.", UI_COL_OK, "", UI_COL_BG,
                          UI_COL_BG, 0);
        ui_clear_row(y + 1);
        scr_setXY(UI_LEFT_COL, y + 2);
        ui_fg(UI_COL_TEXT);
        return 0;
      }
    }
    delay_ms(UI_POLL_MS);
    ticks--;
  }

  ui_draw_split_row(y, "Starting now...", bar_col, "", UI_COL_BG, UI_COL_BG, 0);
  ui_draw_progress_bar(UI_LEFT_COL, y + 1, UI_CONTENT_W, 0, bar_col,
                       UI_COL_TRACK);
  scr_setXY(UI_LEFT_COL, y + 2);
  ui_fg(UI_COL_TEXT);
  return 1;
}

static void scroll_to_show(int idx, int visible, int *top) {
  if (idx < *top)
    *top = idx;
  if (idx >= *top + visible)
    *top = idx - visible + 1;
  if (*top < 0)
    *top = 0;
}

int pick_items(const char *section, const char *header_right,
               const char *title, const char *col_header, char items[][280],
               int count, int selected[], int allow_auto_single) {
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
    ui_fg(UI_COL_WARN);
    scr_printf("no pad - selecting first only: %.40s\n", items[0]);
    ui_fg(UI_COL_TEXT);
    selected[0] = 1;
    return 1;
  }

  ui_clear();
  ui_draw_header(section, header_right);

  if (col_header && col_header[0] != '\0') {
    char hdr[UI_CONTENT_W + 1];
    snprintf(hdr, sizeof(hdr), "  SEL  %.63s", col_header);
    ui_draw_bar_row(UI_COL_HDR_ROW, hdr, UI_COL_DIM, UI_COL_BG);
  } else {
    ui_clear_row(UI_COL_HDR_ROW);
  }

  static const ui_key_hint_t keys[] = {
      {"D-PAD", "Move", UI_COL_KEY_NEUTRAL},
      {"O", "Toggle", UI_COL_KEY_CIRCLE},
      {"X", "Confirm", UI_COL_KEY_CROSS},
      {"/\\", "Back", UI_COL_KEY_TRI},
  };
  ui_draw_footer_keys(keys, 4);

  const int list_y = UI_BODY_ROW;
  const int max_visible = UI_STATUS_ROW - list_y - 1;
  int visible = max_visible > 0 ? max_visible : 1;
  if (visible > count)
    visible = count;

  int idx = 0;
  int top = 0;
  int prev_pressed = pad_snapshot();
  int hold_dir = 0; /* -1 = up held, +1 = down held, 0 = none */
  int hold_ms = 0;
  int dirty = 1;

  for (;;) {
    if (dirty) {
      int n_sel = 0;
      for (i = 0; i < count; i++)
        if (selected[i])
          n_sel++;
      scroll_to_show(idx, visible, &top);

      char badge[40];
      snprintf(badge, sizeof(badge), "%d / %d selected", n_sel, count);
      ui_draw_title_badge(UI_TITLE_ROW, title ? title : "Select Items",
                          UI_COL_TEXT, badge,
                          n_sel > 0 ? UI_COL_BG : UI_COL_MUTED,
                          n_sel > 0 ? UI_COL_OK : UI_COL_CARD);

      int r;
      for (r = 0; r < visible; r++) {
        i = top + r;
        int y = list_y + r;
        if (i >= count) {
          ui_clear_row(y);
          continue;
        }
        int is_cur = (i == idx);
        int is_sel = selected[i];

        uint32_t bg = (r % 2 == 0) ? UI_COL_CARD : UI_COL_CARD_ALT;
        uint32_t stripe = bg;
        uint32_t check_fg = is_sel ? UI_COL_OK : UI_COL_DIM;
        uint32_t text_fg = is_sel ? UI_COL_OK : UI_COL_TEXT;

        if (is_cur) {
          bg = UI_COL_SEL_BG;
          stripe = is_sel ? UI_COL_OK : UI_COL_ACCENT;
          text_fg = UI_COL_TEXT;
          check_fg = is_sel ? UI_COL_OK : UI_COL_ACCENT;
        } else if (is_sel) {
          bg = UI_COL_SEL_OK_BG;
          stripe = UI_COL_OK;
        }

        scr_setbgcolor(UI_COL_BG);
        scr_clearline(y);
        scr_setXY(UI_LEFT_COL, y);

        /* Left accent stripe (1 col) */
        scr_setbgcolor(stripe);
        scr_setfontcolor(stripe);
        scr_printf(" ");

        /* Checkbox pill (6 cols: " [*]  " or " [ ]  ") */
        scr_setbgcolor(bg);
        scr_setfontcolor(check_fg);
        scr_printf("%s", is_sel ? " [*]  " : " [ ]  ");

        /* Item text (65 cols total incl. 1-col right pad) */
        char text_buf[66];
        snprintf(text_buf, sizeof(text_buf), "%.64s", items[i]);
        draw_padded_segment(text_buf, 65, text_fg, bg);
        scr_setbgcolor(UI_COL_BG);
      }

      if (count > visible) {
        char left_st[52];
        char right_st[32];
        snprintf(left_st, sizeof(left_st), "Showing %d-%d of %d", top + 1,
                 top + visible, count);
        snprintf(right_st, sizeof(right_st), "%s%s%s",
                 top > 0 ? "^ More above" : "",
                 (top > 0 && top + visible < count) ? "   " : "",
                 (top + visible < count) ? "v More below" : "");
        ui_draw_split_row(UI_STATUS_ROW, left_st, UI_COL_MUTED, right_st,
                          UI_COL_ACCENT, UI_COL_BG, 0);
      } else {
        ui_draw_split_row(
            UI_STATUS_ROW,
            "Tip: Press [X] directly to pick the highlighted row.", UI_COL_DIM,
            "", UI_COL_BG, UI_COL_BG, 0);
      }

      ui_fg(UI_COL_TEXT);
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
