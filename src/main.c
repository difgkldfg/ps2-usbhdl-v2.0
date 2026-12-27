#include <debug.h>
#include <dirent.h>
#include <kernel.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "hdl.h"
#include "iop.h"
#include "iso.h"
#include "ui.h"

/* Format "<free> free" for the top-right header badge. */
static void format_hdd_badge(char *out, size_t out_sz) {
  uint32_t free_mb = 0;
  if (hdd_get_free_mb(&free_mb, NULL) == 0) {
    char sz[24];
    ui_fmt_size(free_mb, sz, sizeof(sz));
    snprintf(out, out_sz, "%s free", sz);
  } else {
    snprintf(out, out_sz, "HDD N/A");
  }
}

/* Format a USB ISO path into a compact, readable picker row showing
 * its OPL folder tag and a shortened filename without "mass:/". */
static void format_iso_display(const char *path, char *out, size_t out_sz) {
  const char *tag = "[USB]";
  const char *name = path;
  if (strncmp(path, "mass:/DVD/", 10) == 0) {
    tag = "[DVD]";
    name = path + 10;
  } else if (strncmp(path, "mass:/CD/", 9) == 0) {
    tag = "[CD] ";
    name = path + 9;
  } else if (strncmp(path, "mass:/", 6) == 0) {
    tag = "[USB]";
    name = path + 6;
  }
  char short_name[56];
  ui_short_path(name, short_name, sizeof(short_name));
  snprintf(out, out_sz, "%s  %.55s", tag, short_name);
}

/* Append a status card row at the current cursor row without wrapping. */
static void log_card_line(uint32_t accent, const char *text, uint32_t fg) {
  int y = scr_getY();
  if (y >= UI_STATUS_ROW)
    y = UI_STATUS_ROW - 1;
  ui_draw_card_row(y, accent, text, fg, UI_COL_CARD);
  scr_setXY(UI_LEFT_COL, y + 1);
}

/* Run the create + format + stream sequence for one planned ISO.
 * Returns STREAM_OK on success, STREAM_CANCELLED if the copy was
 * cancelled with Triangle, or STREAM_ERROR on any failure. Any
 * failure or cancellation after the partition exists removes the
 * partial installation so the HDD never keeps a broken game. */
static int install_one(const install_plan_t *plan, const char *iso_path) {
  if (!plan->valid) {
    log_card_line(UI_COL_ERR, "  Error: invalid install plan.", UI_COL_ERR);
    return STREAM_ERROR;
  }

  int exists = partition_exists(plan->partition_name);
  if (exists < 0) {
    log_card_line(UI_COL_ERR, "  Error: cannot read hdd0: partition list.",
                  UI_COL_ERR);
    return STREAM_ERROR;
  }
  if (exists == 2) {
    char msg[UI_CONTENT_W + 1];
    snprintf(msg, sizeof(msg), "  Error: %.36s is not HDL (refused).",
             plan->partition_name);
    log_card_line(UI_COL_ERR, msg, UI_COL_ERR);
    return STREAM_ERROR;
  }
  if (exists == 1) {
    char msg[UI_CONTENT_W + 1];
    snprintf(msg, sizeof(msg), "  Removing old copy of %.38s...",
             plan->partition_name);
    log_card_line(UI_COL_WARN, msg, UI_COL_WARN);
    int rret = partition_remove(plan->partition_name);
    if (rret < 0) {
      snprintf(msg, sizeof(msg), "  Remove failed (code %d).", rret);
      log_card_line(UI_COL_ERR, msg, UI_COL_ERR);
      return STREAM_ERROR;
    }
  }

  if (execute_install(plan) < 0) {
    log_card_line(UI_COL_ERR, "  Error: partition create/format failed.",
                  UI_COL_ERR);
    return STREAM_ERROR;
  }

  int sret = stream_iso_to_partition(plan, iso_path);
  if (sret != STREAM_OK) {
    char msg[UI_CONTENT_W + 1];
    snprintf(msg, sizeof(msg), "  Cleaning up partial partition %.32s...",
             plan->partition_name);
    log_card_line(UI_COL_WARN, msg, UI_COL_WARN);
    int rret = partition_remove(plan->partition_name);
    if (rret < 0) {
      snprintf(msg, sizeof(msg), "  Cleanup failed (code %d).", rret);
      log_card_line(UI_COL_ERR, msg, UI_COL_ERR);
    }
  }
  return sret;
}

/* Scan one directory for single-file ISOs (*.iso) and first parts of
 * split sets (*.iso.001). Appends logical paths (without the .001
 * suffix) to isos[] and accumulates the raw entry count. Missing
 * directories are silently ignored. */
static void scan_iso_dir(const char *dir, char isos[][280], int *iso_count,
                         int *entry_count, int *truncated) {
  DIR *d = opendir(dir);
  if (!d)
    return;

  struct dirent *de;
  while ((de = readdir(d)) != NULL) {
    (*entry_count)++;
    if (ends_with_iso(de->d_name)) {
      if (*iso_count >= MAX_ISOS) {
        if (truncated)
          *truncated = 1;
        continue;
      }
      snprintf(isos[*iso_count], sizeof(isos[0]), "%s%s", dir, de->d_name);
      (*iso_count)++;
    } else if (is_iso_split_first_part(de->d_name)) {
      /* Split set — strip the trailing ".001" so the picker shows
       * the logical path. iso_file_open will probe parts itself. */
      if (*iso_count >= MAX_ISOS) {
        if (truncated)
          *truncated = 1;
        continue;
      }
      char base[260];
      size_t name_len = strlen(de->d_name);
      size_t base_len = name_len - 4;
      if (base_len >= sizeof(base))
        continue;
      memcpy(base, de->d_name, base_len);
      base[base_len] = 0;
      snprintf(isos[*iso_count], sizeof(isos[0]), "%s%s", dir, base);
      (*iso_count)++;
    }
  }
  closedir(d);
}

/* Install flow: enumerate USB ISOs (root, DVD/, CD/), batch-pick,
 * plan + validate everything, check free space, confirm replacements,
 * then install after a cancellable 10-second countdown. */
static void plan_install_from_usb(void) {
  char badge[32];
  format_hdd_badge(badge, sizeof(badge));

  ui_clear();
  ui_draw_header("Install from USB", badge);
  ui_draw_title(UI_TITLE_ROW, "Scanning USB Drive", UI_COL_ACCENT);
  ui_draw_footer("Please wait - detecting USB mass-storage device...");

  ui_draw_status_card(
      UI_BODY_ROW + 1, UI_COL_ACCENT, "  WAITING FOR USB DRIVE",
      "  Checking mass:/ for FAT32 or exFAT storage...",
      "  ISOs are scanned from /, /DVD/, and /CD/ automatically.");

  DIR *d = NULL;
  int tries;
  for (tries = 0; tries < 30; tries++) {
    int pct = ((tries + 1) * 100) / 30;
    ui_draw_progress_bar(UI_LEFT_COL, UI_BODY_ROW + 8, UI_CONTENT_W, pct,
                         UI_COL_ACCENT, UI_COL_TRACK);
    d = opendir("mass:/");
    if (d)
      break;
    delay_ms(100);
  }
  if (!d) {
    ui_clear();
    ui_draw_header("Install from USB", badge);
    ui_draw_title_badge(UI_TITLE_ROW, "No USB Drive Detected", UI_COL_ERR,
                        "NOT FOUND", UI_COL_KEY_TEXT, UI_COL_ERR);
    ui_draw_status_card(
        UI_BODY_ROW + 1, UI_COL_ERR, "  USB DEVICE UNAVAILABLE",
        "  No USB mass-storage drive responded after 3 seconds.",
        "  Insert a FAT32 or exFAT USB stick and try again.");
    return;
  }
  closedir(d);

  static char isos[MAX_ISOS][280];
  int iso_count = 0;
  int total = 0;
  int iso_truncated = 0;
  scan_iso_dir("mass:/", isos, &iso_count, &total, &iso_truncated);
  scan_iso_dir("mass:/DVD/", isos, &iso_count, &total, &iso_truncated);
  scan_iso_dir("mass:/CD/", isos, &iso_count, &total, &iso_truncated);

  if (iso_count == 0) {
    char detail[UI_CONTENT_W + 1];
    snprintf(detail, sizeof(detail),
             "  No .iso or .iso.001 files found (%d entries scanned).", total);
    ui_clear();
    ui_draw_header("Install from USB", badge);
    ui_draw_title_badge(UI_TITLE_ROW, "No ISO Images Found", UI_COL_WARN,
                        "EMPTY", UI_COL_BG, UI_COL_WARN);
    ui_draw_status_card(UI_BODY_ROW + 1, UI_COL_WARN, "  NOTHING TO INSTALL",
                        detail,
                        "  Place PS2 ISOs inside /, /DVD/, or /CD/ on USB.");
    return;
  }

  static char iso_display[MAX_ISOS][280];
  int i;
  for (i = 0; i < iso_count; i++)
    format_iso_display(isos[i], iso_display[i], sizeof(iso_display[0]));

  static int selected[MAX_ISOS];
  int n_selected = pick_items("Install from USB", badge, "Select ISO Images",
                              "SRC    GAME IMAGE", iso_display, iso_count,
                              selected, 1);
  if (n_selected == 0) {
    ui_clear();
    ui_draw_header("Install from USB", badge);
    ui_draw_title(UI_TITLE_ROW, "Cancelled", UI_COL_MUTED);
    ui_draw_status_card(UI_BODY_ROW + 1, UI_COL_RULE, "  SELECTION CANCELLED",
                        "  No games were selected for installation.",
                        "  Nothing was written or deleted.");
    return;
  }

  uint32_t hdd_max_part_mb = hdd_get_max_partition_size_mb();
  if (hdd_max_part_mb == 0) {
    ui_clear();
    ui_draw_header("Install Error", badge);
    ui_draw_title_badge(UI_TITLE_ROW, "HDD Unavailable", UI_COL_ERR, "ERROR",
                        UI_COL_KEY_TEXT, UI_COL_ERR);
    ui_draw_status_card(
        UI_BODY_ROW + 1, UI_COL_ERR, "  CANNOT ACCESS INTERNAL HDD",
        "  HDD was not detected or is not APA-formatted.",
        "  Check your Network Adapter / HDD and try again.");
    return;
  }

  ui_clear();
  ui_draw_header("Install Plan", badge);
  ui_draw_title(UI_TITLE_ROW, "Checking Selected ISO Images...", UI_COL_ACCENT);
  ui_draw_footer("Please wait - reading ISO9660 headers and SYSTEM.CNF...");

  static install_plan_t plans[MAX_ISOS];
  int invalid = 0;
  int compact = (n_selected > 2);
  int row = UI_BODY_ROW;

  if (compact) {
    ui_draw_bar_row(UI_COL_HDR_ROW,
                    "  PARTITION               SIZE     TYPE   LAYOUT",
                    UI_COL_DIM, UI_COL_BG);
  }

  int shown = 0;
  int row_idx = 0;
  for (i = 0; i < iso_count; i++) {
    if (!selected[i])
      continue;
    int ok = (compute_install_plan(isos[i], &plans[i], hdd_max_part_mb) == 0 &&
              plans[i].valid);
    if (!ok) {
      plans[i].valid = 0;
      invalid++;
    }
    if (compact) {
      if (row >= UI_STATUS_ROW - 2)
        continue;
      uint32_t bg = (row_idx % 2 == 0) ? UI_COL_CARD : UI_COL_CARD_ALT;
      char line[96];
      if (!ok) {
        char short_iso[52];
        ui_short_path(isos[i], short_iso, sizeof(short_iso));
        snprintf(line, sizeof(line), " INVALID   %.52s", short_iso);
        ui_draw_card_row(row, UI_COL_ERR, line, UI_COL_ERR, bg);
      } else {
        const char *media = plans[i].disc_type == 0x12
                                ? "CD"
                                : (plans[i].layer1_start > 0 ? "DVD9" : "DVD");
        char sub_note[16];
        if (plans[i].subs_needed > 0)
          snprintf(sub_note, sizeof(sub_note), "+%d sub", plans[i].subs_needed);
        else
          sub_note[0] = '\0';
        snprintf(line, sizeof(line), " %-22.22s  %5u MB  %-4s   %-4.4s %.10s",
                 plans[i].partition_name, (unsigned)plans[i].iso_size_mb, media,
                 plans[i].main_size_str ? plans[i].main_size_str : "",
                 sub_note);
        ui_draw_card_row(row, UI_COL_ACCENT, line, UI_COL_TEXT, bg);
      }
      row++;
      row_idx++;
      shown++;
    } else {
      if (row + 5 >= UI_STATUS_ROW)
        continue;
      char short_iso[56];
      ui_short_path(isos[i], short_iso, sizeof(short_iso));
      char file_line[UI_CONTENT_W + 1];
      snprintf(file_line, sizeof(file_line), "  File:       %.52s", short_iso);
      uint32_t stripe = ok ? UI_COL_ACCENT : UI_COL_ERR;
      ui_draw_card_blank(row, stripe, UI_COL_CARD);
      ui_draw_card_row(row + 1, stripe, file_line, UI_COL_TEXT, UI_COL_CARD);
      scr_setXY(UI_LEFT_COL, row + 2);
      print_install_plan(&plans[i]);
      row = scr_getY();
      ui_draw_card_blank(row, stripe, UI_COL_CARD);
      row += 2; /* 1-row gap between detailed cards */
      shown++;
    }
  }

  if (compact && n_selected > shown) {
    char more[48];
    snprintf(more, sizeof(more), "+ %d more selected game(s) queued",
             n_selected - shown);
    ui_draw_split_row(UI_STATUS_ROW, more, UI_COL_MUTED, "", UI_COL_BG,
                      UI_COL_BG, 0);
  } else if (iso_truncated) {
    char note[64];
    snprintf(note, sizeof(note),
             "Note: USB picker shows first %d ISOs (limit reached).", MAX_ISOS);
    ui_draw_split_row(UI_STATUS_ROW, note, UI_COL_WARN, "", UI_COL_BG,
                      UI_COL_BG, 0);
  }

  /* Two selected ISOs mapping to the same partition would overwrite
   * each other mid-batch; reject the batch as invalid too. */
  int duplicate = 0;
  for (i = 0; i < iso_count; i++) {
    if (!selected[i] || !plans[i].valid)
      continue;
    int j;
    for (j = i + 1; j < iso_count; j++) {
      if (!selected[j] || !plans[j].valid)
        continue;
      if (strcmp(plans[i].partition_name, plans[j].partition_name) == 0)
        duplicate++;
    }
  }

  /* Stop the whole batch before touching the HDD if anything failed. */
  if (invalid > 0 || duplicate > 0) {
    ui_draw_title_badge(UI_TITLE_ROW, "Install Plan Failed", UI_COL_ERR,
                        "ABORTED", UI_COL_KEY_TEXT, UI_COL_ERR);
    char emsg[96];
    if (invalid > 0 && duplicate > 0)
      snprintf(emsg, sizeof(emsg),
               "  %d invalid ISO(s) and %d duplicate ID(s). Nothing written.",
               invalid, duplicate);
    else if (duplicate > 0)
      snprintf(emsg, sizeof(emsg),
               "  %d duplicate partition ID(s) detected. Nothing written.",
               duplicate);
    else
      snprintf(emsg, sizeof(emsg),
               "  %d invalid ISO(s) detected. Nothing was written or deleted.",
               invalid);
    ui_draw_card_row(UI_STATUS_ROW - 1, UI_COL_ERR, emsg, UI_COL_ERR,
                     UI_COL_CARD);
    ui_fg(UI_COL_TEXT);
    return;
  }

  /* Ask before replacing any existing HDL partition; refuse non-HDL. */
  uint64_t reclaim_mb = 0;
  for (i = 0; i < iso_count; i++) {
    if (!selected[i])
      continue;
    int exists = partition_exists(plans[i].partition_name);
    if (exists < 0) {
      ui_clear();
      ui_draw_header("Install Error", badge);
      ui_draw_title_badge(UI_TITLE_ROW, "Cannot Read HDD", UI_COL_ERR, "ERROR",
                          UI_COL_KEY_TEXT, UI_COL_ERR);
      ui_draw_status_card(
          UI_BODY_ROW + 1, UI_COL_ERR, "  HDD ENUMERATION FAILED",
          "  Could not read the hdd0: partition list.",
          "  Nothing was written or deleted.");
      return;
    }
    if (exists == 2) {
      char line1[UI_CONTENT_W + 1];
      snprintf(line1, sizeof(line1), "  %.38s is NOT an HDL game.",
               plans[i].partition_name);
      ui_clear();
      ui_draw_header("Safety Abort", badge);
      ui_draw_title_badge(UI_TITLE_ROW, "Partition Name Collision", UI_COL_ERR,
                          "REFUSED", UI_COL_KEY_TEXT, UI_COL_ERR);
      ui_draw_status_card(
          UI_BODY_ROW + 1, UI_COL_ERR, "  PROTECTED PARTITION DETECTED", line1,
          "  Refusing to overwrite. Nothing was written or deleted.");
      return;
    }
    if (exists == 1) {
      if (confirm_replace(plans[i].partition_name)) {
        int old_mb = partition_total_mb(plans[i].partition_name);
        if (old_mb > 0)
          reclaim_mb += (uint64_t)old_mb;
      } else {
        selected[i] = 0;
      }
    }
  }

  uint64_t need_mb = 0;
  n_selected = 0;
  for (i = 0; i < iso_count; i++) {
    if (!selected[i])
      continue;
    n_selected++;
    need_mb += (uint64_t)plans[i].main_part_size_mb +
               (uint64_t)plans[i].subs_total_size_mb;
  }
  if (n_selected == 0) {
    ui_clear();
    ui_draw_header("Install from USB", badge);
    ui_draw_title(UI_TITLE_ROW, "Nothing to Install", UI_COL_MUTED);
    ui_draw_status_card(UI_BODY_ROW + 1, UI_COL_OK, "  EXISTING GAMES KEPT",
                        "  All conflicting games were left untouched.",
                        "  Nothing was written or deleted.");
    return;
  }

  /* Verify free space (including confirmed replacements) before writing. */
  uint32_t free_mb = 0;
  if (hdd_get_free_mb(&free_mb, NULL) < 0) {
    ui_clear();
    ui_draw_header("Install Error", badge);
    ui_draw_title_badge(UI_TITLE_ROW, "HDD Unavailable", UI_COL_ERR, "ERROR",
                        UI_COL_KEY_TEXT, UI_COL_ERR);
    ui_draw_status_card(UI_BODY_ROW + 1, UI_COL_ERR,
                        "  CANNOT ACCESS INTERNAL HDD",
                        "  HDD was not detected or is not APA-formatted.",
                        "  Nothing was written or deleted.");
    return;
  }
  if (need_mb > (uint64_t)free_mb + reclaim_mb) {
    char need_sz[24], free_sz[24];
    ui_fmt_size((uint32_t)need_mb, need_sz, sizeof(need_sz));
    ui_fmt_size(free_mb, free_sz, sizeof(free_sz));
    char line1[128];
    if (reclaim_mb > 0) {
      char rec_sz[24];
      ui_fmt_size((uint32_t)reclaim_mb, rec_sz, sizeof(rec_sz));
      snprintf(line1, sizeof(line1), "  Need %s  |  Free %s (+ %s reclaimed)",
               need_sz, free_sz, rec_sz);
    } else {
      snprintf(line1, sizeof(line1), "  Need %s  |  Available %s", need_sz,
               free_sz);
    }
    ui_clear();
    ui_draw_header("Not Enough Space", badge);
    ui_draw_title_badge(UI_TITLE_ROW, "Insufficient HDD Space", UI_COL_ERR,
                        "ABORTED", UI_COL_KEY_TEXT, UI_COL_ERR);
    ui_draw_status_card(UI_BODY_ROW + 1, UI_COL_ERR, "  HDD SPACE CHECK FAILED",
                        line1, "  Free up space and try again.");
    return;
  }

  ui_clear();
  ui_draw_header("Confirm Install", badge);
  ui_draw_title_badge(UI_TITLE_ROW, "Ready to Install", UI_COL_WARN, "WET RUN",
                      UI_COL_BG, UI_COL_WARN);

  static const ui_key_hint_t cancel_keys[] = {
      {"/\\", "Cancel before writing begins", UI_COL_KEY_TRI},
  };
  ui_draw_footer_keys(cancel_keys, 1);

  char need_sz[24], free_sz[24];
  ui_fmt_size((uint32_t)need_mb, need_sz, sizeof(need_sz));
  ui_fmt_size(free_mb, free_sz, sizeof(free_sz));

  char q_line[UI_CONTENT_W + 1];
  snprintf(q_line, sizeof(q_line), "  Games queued:      %d game%s", n_selected,
           n_selected == 1 ? "" : "s");
  char n_line[UI_CONTENT_W + 1];
  snprintf(n_line, sizeof(n_line), "  Space required:    %s (%lu MB)", need_sz,
           (unsigned long)need_mb);
  char f_line[128];
  if (reclaim_mb > 0) {
    char rec_sz[24];
    ui_fmt_size((uint32_t)reclaim_mb, rec_sz, sizeof(rec_sz));
    snprintf(f_line, sizeof(f_line),
             "  Space available:   %s (+ %s from replaced)", free_sz, rec_sz);
  } else {
    snprintf(f_line, sizeof(f_line), "  Space available:   %s (%lu MB)",
             free_sz, (unsigned long)free_mb);
  }

  ui_draw_card_blank(UI_BODY_ROW + 1, UI_COL_WARN, UI_COL_CARD);
  ui_draw_card_row(UI_BODY_ROW + 2, UI_COL_WARN, q_line, UI_COL_TEXT,
                   UI_COL_CARD);
  ui_draw_card_row(UI_BODY_ROW + 3, UI_COL_WARN, n_line, UI_COL_OK,
                   UI_COL_CARD);
  ui_draw_card_row(UI_BODY_ROW + 4, UI_COL_WARN, f_line, UI_COL_MUTED,
                   UI_COL_CARD);
  ui_draw_card_row(UI_BODY_ROW + 5, UI_COL_WARN,
                   "  Confirmed replacements are removed before copying.",
                   UI_COL_DIM, UI_COL_CARD);
  ui_draw_card_blank(UI_BODY_ROW + 6, UI_COL_WARN, UI_COL_CARD);

  scr_setXY(UI_LEFT_COL, UI_BODY_ROW + 9);
  if (!countdown_or_cancel(10, 0)) {
    ui_draw_status_card(UI_BODY_ROW + 12, UI_COL_OK, "  INSTALL ABORTED",
                        "  Cancelled before any HDD changes were made.",
                        "  Nothing was written or deleted.");
    return;
  }

  int ok = 0, failed = 0, cancelled = 0;
  int batch_idx = 0;
  for (i = 0; i < iso_count; i++) {
    if (!selected[i])
      continue;
    batch_idx++;
    ui_clear();
    char hdr[48];
    snprintf(hdr, sizeof(hdr), "Installing (%d/%d)", batch_idx, n_selected);
    ui_draw_header(hdr, plans[i].partition_name);
    ui_draw_title(UI_TITLE_ROW, "Preparing Partition...", UI_COL_ACCENT);
    ui_draw_footer("Please wait - creating and formatting HDD partition...");
    scr_setXY(UI_LEFT_COL, UI_BODY_ROW + 1);

    int iret = install_one(&plans[i], isos[i]);
    if (iret == STREAM_OK) {
      ok++;
    } else if (iret == STREAM_CANCELLED) {
      cancelled = 1;
      break;
    } else {
      failed++;
    }
  }

  ui_clear();
  format_hdd_badge(badge, sizeof(badge));
  ui_draw_header("Install Summary", badge);

  uint32_t sum_col = UI_COL_OK;
  const char *sum_title = "All Games Installed";
  const char *sum_badge = "SUCCESS";
  uint32_t sum_badge_fg = UI_COL_BG;
  if (cancelled) {
    sum_col = UI_COL_WARN;
    sum_title = "Installation Cancelled";
    sum_badge = "CANCELLED";
  } else if (failed > 0) {
    sum_col = UI_COL_WARN;
    sum_title = "Finished With Errors";
    sum_badge = "PARTIAL";
  }
  ui_draw_title_badge(UI_TITLE_ROW, sum_title, sum_col, sum_badge, sum_badge_fg,
                      sum_col);

  char line1[112];
  snprintf(line1, sizeof(line1), "  Succeeded: %d     |     Failed: %d%s", ok,
           failed, cancelled ? "     |     Remaining skipped" : "");
  const char *line2 =
      cancelled ? "  Partial game data was removed to keep your HDD clean."
      : failed > 0 ? "  Check failed ISOs and free space before retrying."
                   : "  Launch Open PS2 Loader (OPL) to play your new games.";
  ui_draw_status_card(UI_BODY_ROW + 1, sum_col, "  BATCH RESULT", line1, line2);
  ui_fg(UI_COL_TEXT);
}

/* Manage flow: list installed HDL partitions, batch-pick, delete
 * after a cancellable 10-second confirmation window. */
static void manage_hdl_partitions(void) {
  char badge[32];
  format_hdd_badge(badge, sizeof(badge));

  uint32_t free_mb = 0;
  if (hdd_get_free_mb(&free_mb, NULL) < 0) {
    ui_clear();
    ui_draw_header("Manage Games", badge);
    ui_draw_title_badge(UI_TITLE_ROW, "HDD Unavailable", UI_COL_ERR, "ERROR",
                        UI_COL_KEY_TEXT, UI_COL_ERR);
    ui_draw_status_card(UI_BODY_ROW + 1, UI_COL_ERR,
                        "  CANNOT ACCESS INTERNAL HDD",
                        "  HDD was not detected or is not APA-formatted.",
                        "  Check your Network Adapter / HDD and try again.");
    return;
  }

  static char names[MAX_PARTS][33];
  static uint32_t sizes[MAX_PARTS];
  int truncated = 0;
  int n = list_hdl_partitions(names, sizes, MAX_PARTS, &truncated);
  if (n < 0) {
    ui_clear();
    ui_draw_header("Manage Games", badge);
    ui_draw_title_badge(UI_TITLE_ROW, "Cannot Read HDD", UI_COL_ERR, "ERROR",
                        UI_COL_KEY_TEXT, UI_COL_ERR);
    ui_draw_status_card(UI_BODY_ROW + 1, UI_COL_ERR,
                        "  HDD ENUMERATION FAILED",
                        "  Could not read the hdd0: partition list.",
                        "  Nothing was deleted.");
    return;
  }
  if (n == 0) {
    ui_clear();
    ui_draw_header("Manage Games", badge);
    ui_draw_title(UI_TITLE_ROW, "No HDL Games Installed", UI_COL_MUTED);
    ui_draw_status_card(UI_BODY_ROW + 1, UI_COL_RULE, "  LIBRARY IS EMPTY",
                        "  No HDLoader game partitions were found on HDD.",
                        "  Install games from USB first to see them here.");
    return;
  }

  static char display[MAX_PARTS][280];
  int i;
  for (i = 0; i < n; i++) {
    char sz[24];
    ui_fmt_size(sizes[i], sz, sizeof(sz));
    snprintf(display[i], sizeof(display[0]), "%-28.32s  %9s  (%5u MB)",
             names[i], sz, (unsigned)sizes[i]);
  }

  static int selected[MAX_PARTS];
  int n_sel = pick_items("Manage Games", badge, "Select Games to Remove",
                         "PARTITION                          SIZE", display, n,
                         selected, 0);
  if (n_sel == 0) {
    ui_clear();
    ui_draw_header("Manage Games", badge);
    ui_draw_title(UI_TITLE_ROW, "Cancelled", UI_COL_MUTED);
    ui_draw_status_card(UI_BODY_ROW + 1, UI_COL_RULE, "  NO CHANGES MADE",
                        "  No installed games were selected for removal.",
                        "  Your HDD library was left untouched.");
    return;
  }

  uint64_t reclaim_mb = 0;
  char preview[UI_CONTENT_W + 1];
  size_t poff = (size_t)snprintf(preview, sizeof(preview), "  ");
  int shown = 0;
  for (i = 0; i < n; i++) {
    if (!selected[i])
      continue;
    reclaim_mb += (uint64_t)sizes[i];
    if (shown < 2 && poff + 24 < sizeof(preview)) {
      poff += (size_t)snprintf(preview + poff, sizeof(preview) - poff,
                               "%s%.20s", shown > 0 ? ", " : "", names[i]);
      shown++;
    }
  }
  if (n_sel > shown && poff + 16 < sizeof(preview))
    snprintf(preview + poff, sizeof(preview) - poff, ", +%d more",
             n_sel - shown);

  char rec_sz[24];
  ui_fmt_size((uint32_t)reclaim_mb, rec_sz, sizeof(rec_sz));
  char del_line1[128];
  snprintf(del_line1, sizeof(del_line1),
           "  Deleting %d game%s  |  Reclaiming ~%s (%lu MB)", n_sel,
           n_sel == 1 ? "" : "s", rec_sz, (unsigned long)reclaim_mb);

  ui_clear();
  ui_draw_header("Confirm Delete", badge);
  ui_draw_title_badge(UI_TITLE_ROW, "Permanently Delete Games", UI_COL_ERR,
                      "DANGER", UI_COL_KEY_TEXT, UI_COL_ERR);

  static const ui_key_hint_t cancel_keys[] = {
      {"/\\", "Cancel before deleting", UI_COL_KEY_TRI},
  };
  ui_draw_footer_keys(cancel_keys, 1);

  ui_draw_card_blank(UI_BODY_ROW + 1, UI_COL_ERR, UI_COL_CARD);
  ui_draw_card_row(UI_BODY_ROW + 2, UI_COL_ERR, del_line1, UI_COL_ERR,
                   UI_COL_CARD);
  ui_draw_card_row(UI_BODY_ROW + 3, UI_COL_ERR, preview, UI_COL_TEXT,
                   UI_COL_CARD);
  ui_draw_card_row(UI_BODY_ROW + 4, UI_COL_ERR,
                   "  This action cannot be undone.", UI_COL_MUTED,
                   UI_COL_CARD);
  ui_draw_card_blank(UI_BODY_ROW + 5, UI_COL_ERR, UI_COL_CARD);

  if (truncated) {
    char note[64];
    snprintf(note, sizeof(note),
             "Note: list showed the first %d partitions (limit reached).",
             MAX_PARTS);
    ui_draw_split_row(UI_STATUS_ROW, note, UI_COL_WARN, "", UI_COL_BG,
                      UI_COL_BG, 0);
  }

  scr_setXY(UI_LEFT_COL, UI_BODY_ROW + 8);
  if (!countdown_or_cancel(10, 1)) {
    ui_draw_status_card(UI_BODY_ROW + 11, UI_COL_OK, "  DELETE ABORTED",
                        "  Cancelled before any partitions were removed.",
                        "  Nothing was deleted.");
    return;
  }

  ui_clear();
  ui_draw_header("Deleting Games", badge);
  ui_draw_title(UI_TITLE_ROW, "Removing Selected Partitions...", UI_COL_WARN);
  ui_draw_footer("Please wait - removing selected games from HDD...");

  int ok = 0, failed = 0;
  uint64_t freed_mb = 0;
  int row = UI_BODY_ROW;
  int row_idx = 0;
  for (i = 0; i < n; i++) {
    if (!selected[i])
      continue;
    uint32_t bg = (row_idx % 2 == 0) ? UI_COL_CARD : UI_COL_CARD_ALT;
    if (row < UI_STATUS_ROW - 2) {
      char label[48];
      snprintf(label, sizeof(label), "%.36s", names[i]);
      ui_draw_card_split_row(row, UI_COL_WARN, label, UI_COL_TEXT, "...",
                             UI_COL_MUTED, bg, 2);
    }
    int rret = partition_remove(names[i]);
    if (rret == 0) {
      ok++;
      freed_mb += (uint64_t)sizes[i];
      if (row < UI_STATUS_ROW - 2) {
        char label[48];
        snprintf(label, sizeof(label), "%.36s", names[i]);
        ui_draw_card_split_row(row, UI_COL_OK, label, UI_COL_TEXT, "REMOVED",
                               UI_COL_OK, bg, 2);
      }
    } else {
      failed++;
      if (row < UI_STATUS_ROW - 2) {
        char label[48];
        char err_st[24];
        snprintf(label, sizeof(label), "%.36s", names[i]);
        snprintf(err_st, sizeof(err_st), "FAIL (%d)", rret);
        ui_draw_card_split_row(row, UI_COL_ERR, label, UI_COL_TEXT, err_st,
                               UI_COL_ERR, bg, 2);
      }
    }
    row++;
    row_idx++;
  }

  format_hdd_badge(badge, sizeof(badge));
  ui_draw_header("Delete Summary", badge);
  if (failed == 0) {
    ui_draw_title_badge(UI_TITLE_ROW, "Delete Complete", UI_COL_OK, "DONE",
                        UI_COL_BG, UI_COL_OK);
  } else {
    ui_draw_title_badge(UI_TITLE_ROW, "Delete Finished With Errors",
                        UI_COL_WARN, "PARTIAL", UI_COL_BG, UI_COL_WARN);
  }

  char freed_sz[24];
  ui_fmt_size((uint32_t)freed_mb, freed_sz, sizeof(freed_sz));
  char summary[128];
  snprintf(summary, sizeof(summary),
           "Removed: %d   |   Failed: %d   |   Freed: ~%s", ok, failed,
           freed_sz);
  ui_draw_split_row(UI_STATUS_ROW - 1, summary, UI_COL_TEXT, "", UI_COL_BG,
                    UI_COL_BG, 0);
  ui_fg(UI_COL_TEXT);
}

int main(int argc, char *argv[]) {
  (void)argc;
  (void)argv;

  ui_theme_init();
  ui_draw_header("USB to HDD", "Build " __DATE__);
  ui_draw_title(UI_TITLE_ROW, "Starting Up", UI_COL_TEXT);
  ui_draw_footer("Please wait - initializing PlayStation 2 hardware...");

  ui_draw_card_blank(UI_BODY_ROW + 1, UI_COL_ACCENT, UI_COL_CARD);
  ui_draw_card_row(UI_BODY_ROW + 2, UI_COL_ACCENT,
                   "  ps2-usbhdl   |   Direct USB-to-HDD Game Installer",
                   UI_COL_ACCENT, UI_COL_CARD);
  ui_draw_card_row(
      UI_BODY_ROW + 3, UI_COL_ACCENT,
      "  Install PS2 ISO games from USB directly to internal HDD.", UI_COL_TEXT,
      UI_COL_CARD);
  ui_draw_card_row(
      UI_BODY_ROW + 4, UI_COL_ACCENT,
      "  No PC or Ethernet required   |   HDLoader / OPL compatible",
      UI_COL_MUTED, UI_COL_CARD);
  ui_draw_card_blank(UI_BODY_ROW + 5, UI_COL_ACCENT, UI_COL_CARD);

  if (boot_iop_with_modules() < 0) {
    ui_draw_footer("Initialization error - reset or power-cycle console");
    SleepThread();
    return 1;
  }

  if (!pad_init()) {
    ui_clear();
    ui_draw_header("Controller Required", "No Pad");
    ui_draw_title_badge(UI_TITLE_ROW, "No Controller Detected", UI_COL_ERR,
                        "STOPPED", UI_COL_KEY_TEXT, UI_COL_ERR);
    scr_setXY(UI_LEFT_COL, UI_BODY_ROW);
    show_hdd();
    ui_draw_status_card(
        UI_BODY_ROW + 7, UI_COL_ERR, "  DUALSHOCK 2 NOT FOUND",
        "  No controller responded on port 1.",
        "  Connect a DualShock 2 controller and re-run ps2-usbhdl.");
    ui_draw_footer("Connect a controller to port 1 and restart");
    SleepThread();
    return 0;
  }

  int exit_now = 0;
  while (!exit_now) {
    char badge[32];
    format_hdd_badge(badge, sizeof(badge));

    ui_clear();
    ui_draw_header("Main Menu", badge);
    ui_draw_title_badge(UI_TITLE_ROW, "Main Menu", UI_COL_TEXT, "READY",
                        UI_COL_BG, UI_COL_OK);

    scr_setXY(UI_LEFT_COL, UI_BODY_ROW);
    show_hdd();

    int mode = pick_mode(UI_BODY_ROW + 6);
    switch (mode) {
    case 0:
      plan_install_from_usb();
      break;
    case 1:
      manage_hdl_partitions();
      break;
    default:
      exit_now = 1;
      break;
    }

    if (!exit_now) {
      ui_draw_footer("Press any button to return to the main menu");
      wait_for_any_button();
    }
  }

  ui_clear();
  ui_draw_header("Exit", "Goodbye");
  ui_draw_title(UI_TITLE_ROW, "Session Finished", UI_COL_ACCENT);
  ui_draw_status_card(
      UI_BODY_ROW + 1, UI_COL_ACCENT, "  THANKS FOR USING PS2-USBHDL",
      "  You can now return to uLaunchELF or launch OPL.",
      "  Press any button to exit.");
  ui_draw_footer("Press any button to exit");
  wait_for_any_button();
  return 0;
}
