#ifndef PS2USBHDL_UI_H
#define PS2USBHDL_UI_H

#include <stddef.h>
#include <stdint.h>

#include "ui_gfx.h"

#define MAX_ISOS 16  /* upper bound for the install-flow ISO list */
#define MAX_PARTS 24 /* upper bound for the manage-flow partition list */

/* Structured entry for the multi-select picker so USB and HDD lists
 * render crisp aligned pill badges and right-aligned metadata. */
typedef struct {
  char tag[8];        /* optional left pill, e.g. "DVD", "CD", "USB" */
  gfx_col_t tag_col;  /* badge fill color */
  gfx_col_t tag_fg;   /* badge text color */
  char label[128];    /* primary row text */
  char meta[32];      /* right-aligned metadata, e.g. "3.98 GB" */
} ui_pick_entry_t;

/* Footer PlayStation button hint item. */
typedef enum {
  UI_KEY_DPAD = 0,
  UI_KEY_CROSS,
  UI_KEY_CIRCLE,
  UI_KEY_TRIANGLE,
  UI_KEY_SQUARE
} ui_key_kind_t;

typedef struct {
  ui_key_kind_t kind;
  const char *label;
} ui_key_hint_t;

/* Tone selector for cards, badges, and status screens. */
typedef enum {
  UI_TONE_ACCENT = 0,
  UI_TONE_OK,
  UI_TONE_WARN,
  UI_TONE_ERR,
  UI_TONE_MUTED
} ui_tone_t;

/* Live state snapshot for the streaming transfer dashboard. */
typedef struct {
  const char *partition_name;
  const char *title;
  const char *media;
  const char *iso_path;
  unsigned total_mb;
  unsigned written_mb;
  int pct;
  int mount_st;  /* 0 pending, 1 ok, -1 fail */
  int open_st;   /* 0 pending, 1 ok, -1 fail */
  int iso_st;    /* 0 pending, 1 ok, -1 fail */
  int iso_parts; /* >1 for split sets */
  const char *speed_str;
  const char *elapsed_str;
  const char *eta_str;
  const char *status_msg;
  ui_tone_t status_tone;
} ui_stream_view_t;

/* Live state for HDD summary panel rendered inside Main Menu & No-Pad. */
typedef struct {
  int present;
  uint32_t free_mb;
  uint32_t total_mb;
  uint32_t max_part_mb;
  int pfs_count;
  char pfs_summary[64];
} ui_hdd_info_t;

/* Step entry for live install preparation screen. */
#define UI_MAX_PREP_STEPS 8
typedef struct {
  char label[64];
  char status[20];
  ui_tone_t tone;
} ui_prep_step_t;

/* Initialize graphical UI (gsKit + fonts + icons). */
void ui_theme_init(void);

/* Shared screen chrome helpers. */
void ui_draw_header(const char *section, const char *right_badge,
                    ui_tone_t badge_tone);
void ui_draw_title(const char *title, ui_tone_t tone, const char *badge,
                   ui_tone_t badge_tone);
void ui_draw_footer_msg(const char *text);
void ui_draw_footer_keys(const ui_key_hint_t *keys, int count);

/* Draw a complete framed message / status card screen immediately. */
void ui_show_message(const char *section, const char *hdd_badge,
                     const char *title, const char *title_badge,
                     ui_tone_t tone, gfx_icon_t icon, const char *heading,
                     const char *line1, const char *line2,
                     const char *footer_msg);

/* Draw the startup splash & IOP module boot progress frame. */
void ui_boot_render(int step, int total, const char *label, ui_tone_t tone,
                    const char *errors[], int err_count,
                    const char *footer_msg);

/* Render one frame of the USB scan progress screen. */
void ui_usb_scan_render(const char *hdd_badge, int pct);

/* Draw the HDD storage summary glass card at `y`. */
void ui_draw_hdd_card(float y, const ui_hdd_info_t *info);

/* Show a complete "No Controller" error screen. */
void ui_show_no_pad(const ui_hdd_info_t *hdd);

/* Show the clean exit goodbye screen. */
void ui_show_exit(void);

/* Format a MiB value concisely using integer math ("3.98 GB" / "820 MB"). */
void ui_fmt_size(uint32_t mb, char *out, size_t out_sz);

/* Format seconds as "M:SS" or "H:MM:SS" when >= 1 hour. */
void ui_fmt_time(unsigned secs, char *out, size_t out_sz);

/* Strip leading "mass:/" and middle-truncate paths longer than out_sz - 1. */
void ui_short_path(const char *path, char *out, size_t out_sz);

/* Real kernel-backed delay (DelayThread under the hood). */
void delay_ms(int ms);

/* Bring up controller port 0 / slot 0 once. Returns 1 if connected. */
int pad_init(void);

/* Top-level interactive main menu with HDD summary card + 3 glass action
 * cards. Returns 0 = install, 1 = manage, -1 = exit. */
int pick_mode(const char *hdd_badge, const ui_hdd_info_t *hdd);

/* Interactive modal dialog asking whether to replace an existing HDL
 * partition. Returns 1 on Cross (replace), 0 on Circle/Triangle (keep)
 * or if no controller is connected. */
int confirm_replace(const char *partition_name);

/* D-pad navigable multi-select picker with pill tags, circular checkbox
 * icons, smooth scrollbar, and DualShock button footer.
 * Writes 1/0 into selected[]; returns count (0 = cancelled with Triangle). */
int pick_items(const char *section, const char *header_right,
               const char *title, const char *col_left, const char *col_right,
               const ui_pick_entry_t *entries, int count, int selected[],
               int allow_auto_single);

/* Confirmation screen with summary card + live draining countdown bar.
 * Returns 1 if countdown finishes, 0 if cancelled with Triangle. */
int ui_confirm_countdown(const char *section, const char *hdd_badge,
                         const char *title, const char *badge_text,
                         ui_tone_t tone, const char *card_lines[],
                         int line_count, const char *note, int seconds);

/* Render the live partition-creation / format stepper screen. */
void ui_prep_render(const char *section, const char *part_name,
                    const ui_prep_step_t *steps, int step_count);

/* Render one frame of the streaming ISO transfer dashboard. */
void ui_stream_render(const ui_stream_view_t *view);

/* Render the live delete-progress screen (reused for final summary). */
typedef struct {
  char name[40];
  char status[20];
  ui_tone_t tone;
} ui_del_row_t;

void ui_delete_render(const char *section, const char *hdd_badge,
                      const char *title, const char *badge, ui_tone_t tone,
                      const ui_del_row_t *rows, int row_count,
                      const char *summary_line);

/* Install plan review helpers (called during plan validation). */
typedef struct {
  int valid;
  char file_short[60];
  char title[36];
  char partition[36];
  char media[8];
  char size_str[20];
  char layout_str[88];
  int warning_dvd9;
} ui_plan_card_t;

void ui_plan_render(const char *hdd_badge, const char *title, const char *badge,
                    ui_tone_t tone, const ui_plan_card_t *cards, int count,
                    int compact, const char *status_line, ui_tone_t status_tone,
                    const char *footer_msg);

/* Non-blocking Triangle cancel detector inside streaming copy loops. */
void ui_cancel_reset(void);
int ui_poll_cancel(void);

/* Block until the user presses any controller button. */
void wait_for_any_button(void);

#endif
