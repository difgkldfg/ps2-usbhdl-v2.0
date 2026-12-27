#ifndef PS2USBHDL_UI_H
#define PS2USBHDL_UI_H

#include <stddef.h>
#include <stdint.h>

#define MAX_ISOS 16  /* upper bound for the install-flow ISO list */
#define MAX_PARTS 24 /* upper bound for the manage-flow partition list */

/* PS2 GS debug-screen color format: 0x00BBGGRR. */
#define UI_COLOR(r, g, b)                                                      \
  ((uint32_t)(r) | ((uint32_t)(g) << 8) | ((uint32_t)(b) << 16))

/* Cohesive PS2 Midnight Blue palette tuned for high contrast and
 * legibility on both CRT composite and HDMI-scaled displays. */
#define UI_COL_BG UI_COLOR(8, 12, 24)
#define UI_COL_BAR_BG UI_COLOR(14, 24, 48)
#define UI_COL_CARD UI_COLOR(17, 26, 46)
#define UI_COL_CARD_ALT UI_COLOR(13, 20, 36)
#define UI_COL_SEL_BG UI_COLOR(28, 76, 148)
#define UI_COL_SEL_OK_BG UI_COLOR(18, 56, 46)
#define UI_COL_TRACK UI_COLOR(30, 44, 72)
#define UI_COL_RULE UI_COLOR(44, 64, 102)

#define UI_COL_TEXT UI_COLOR(238, 244, 252)
#define UI_COL_MUTED UI_COLOR(160, 178, 204)
#define UI_COL_DIM UI_COLOR(116, 136, 166)
#define UI_COL_ACCENT UI_COLOR(72, 210, 255)
#define UI_COL_OK UI_COLOR(78, 228, 142)
#define UI_COL_WARN UI_COLOR(255, 204, 72)
#define UI_COL_ERR UI_COLOR(255, 102, 102)

/* PlayStation DualShock-inspired keycap badge colors. */
#define UI_COL_KEY_CROSS UI_COLOR(32, 102, 198)
#define UI_COL_KEY_CIRCLE UI_COLOR(194, 58, 72)
#define UI_COL_KEY_TRI UI_COLOR(30, 148, 96)
#define UI_COL_KEY_NEUTRAL UI_COLOR(48, 66, 98)
#define UI_COL_KEY_TEXT UI_COLOR(250, 252, 255)

/* Centered safe layout grid for 80x27 PS2 debug screen.
 * Row 0 and rows 25+ stay clear for CRT overscan safety;
 * columns 0-3 and 76-79 provide symmetric left/right margins. */
#define UI_LEFT_COL 4
#define UI_CONTENT_W 72
#define UI_HEADER_ROW 1
#define UI_TITLE_ROW 3
#define UI_COL_HDR_ROW 4
#define UI_BODY_ROW 5
#define UI_STATUS_ROW 22
#define UI_FOOTER_ROW 24

/* Keycap hint entry for ui_draw_footer_keys(). */
typedef struct {
  const char *key;
  const char *label;
  uint32_t key_bg;
} ui_key_hint_t;

/* Initialize the debug screen, hide the blinking text cursor, apply the
 * color theme, and clear the canvas. */
void ui_theme_init(void);

/* Set foreground color and reset background to UI_COL_BG. */
void ui_fg(uint32_t color);

/* Clear the entire screen using the theme background color and place
 * the cursor at the top-left of the content body area. */
void ui_clear(void);

/* Clear one row `y` with UI_COL_BG and move cursor to UI_LEFT_COL. */
void ui_clear_row(int y);

/* Draw the persistent top app bar with the ps2-usbhdl brand mark,
 * current `section` name, and optional right-aligned status badge. */
void ui_draw_header(const char *section, const char *right);

/* Draw the screen title at row `y`, optionally with a colored pill
 * badge right-aligned on the same row. */
void ui_draw_title(int y, const char *title, uint32_t color);
void ui_draw_title_badge(int y, const char *title, uint32_t title_col,
                         const char *badge, uint32_t badge_fg,
                         uint32_t badge_bg);

/* Draw the persistent bottom footer bar (plain text or keycap pills). */
void ui_draw_footer(const char *hint);
void ui_draw_footer_keys(const ui_key_hint_t *keys, int count);

/* Draw a subtle horizontal hairline rule across the content width. */
void ui_draw_rule(int y, uint32_t color);

/* Draw a full-width solid bar row filled with `bg`. */
void ui_draw_bar_row(int y, const char *text, uint32_t fg, uint32_t bg);

/* Draw a full-width row with left- and right-aligned text on `bg`. */
void ui_draw_split_row(int y, const char *left, uint32_t left_fg,
                       const char *right, uint32_t right_fg, uint32_t bg,
                       int pad);

/* Card row helpers: 1-cell colored left accent bar + card background. */
void ui_draw_card_blank(int y, uint32_t bar_col, uint32_t bg);
void ui_draw_card_row(int y, uint32_t bar_col, const char *text, uint32_t fg,
                      uint32_t bg);
void ui_draw_card_split_row(int y, uint32_t bar_col, const char *left,
                            uint32_t left_fg, const char *right,
                            uint32_t right_fg, uint32_t bg, int pad);

/* Draw a compact elevated message/error card starting at row `y`
 * (occupies 5 rows: top pad, heading, line1, line2, bottom pad). */
void ui_draw_status_card(int y, uint32_t accent, const char *heading,
                         const char *line1, const char *line2);

/* Draw a solid color progress bar starting at column `x`, row `y`. */
void ui_draw_progress_bar(int x, int y, int width, int pct, uint32_t fill_col,
                          uint32_t track_col);

/* Format a MiB value concisely using integer math (e.g. "3.98 GB" or
 * "820 MB"). */
void ui_fmt_size(uint32_t mb, char *out, size_t out_sz);

/* Format seconds as "M:SS" or "H:MM:SS" when >= 1 hour. */
void ui_fmt_time(unsigned secs, char *out, size_t out_sz);

/* Strip a leading "mass:/" prefix and middle-truncate paths longer
 * than out_sz - 1 so both folder and filename remain visible. */
void ui_short_path(const char *path, char *out, size_t out_sz);

/* Real kernel-backed delay (DelayThread under the hood). */
void delay_ms(int ms);

/* Bring up port 0 / slot 0 once and wait for the pad to reach
 * STABLE. Returns 1 if a controller responds within timeout, 0
 * otherwise. Idempotent. */
int pad_init(void);

/* Top-level mode picker drawn as spaced elevated cards at row `y`.
 * Returns 0 = install, 1 = manage, -1 = exit. */
int pick_mode(int start_y);

/* Ask whether an already-installed game may be replaced. Returns 1 on
 * Cross (replace), 0 on Circle/Triangle (keep) or when no pad is
 * connected — never overwrites silently. */
int confirm_replace(const char *partition_name);

/* D-pad navigable multi-select picker rendered with a header, title
 * selection badge, column header, accent-striped zebra rows, scroll
 * status line, and DualShock keycap footer.
 *
 * Writes 1/0 into selected[] for each row; returns selection count
 * (0 = aborted with Triangle). Controls: D-pad move (hold to repeat),
 * Circle toggle, Cross confirm (auto-selects highlighted row if none
 * toggled), Triangle back.
 *
 * When allow_auto_single is non-zero and count == 1, item 0 is marked
 * selected and 1 is returned immediately. Pass 0 for destructive flows
 * like delete so the user always confirms explicitly. */
int pick_items(const char *section, const char *header_right,
               const char *title, const char *col_header, char items[][280],
               int count, int selected[], int allow_auto_single);

/* Show a live draining countdown bar starting at the current cursor
 * row (uses 2 rows: label + solid bar). Triangle aborts; Cross does
 * nothing. When `danger` is non-zero, uses error red instead of
 * warning amber. Returns 1 on completion, 0 if cancelled. */
int countdown_or_cancel(int seconds, int danger);

/* Reset the Triangle cancel edge detector used by ui_poll_cancel().
 * A Triangle button already held when the next poll runs counts as a
 * fresh press so holding Triangle around copy start still cancels. */
void ui_cancel_reset(void);

/* Non-blocking poll for a fresh Triangle press inside copy loops.
 * Returns 1 if Triangle was newly pressed since last poll/reset. */
int ui_poll_cancel(void);

/* Block until the user presses any button. Falls back to SleepThread()
 * if no controller is available. */
void wait_for_any_button(void);

#endif
