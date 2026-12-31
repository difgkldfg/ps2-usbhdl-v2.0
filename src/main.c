#include <dirent.h>
#include <kernel.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "hdl.h"
#include "iop.h"
#include "iso.h"
#include "ui.h"

/* Format "<free> free" for the top-right header pill badge. */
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

/* Populate a structured picker row for a USB ISO path with a crisp
 * color-coded folder badge and shortened filename. */
static void fill_iso_entry(const char *path, ui_pick_entry_t *e) {
  memset(e, 0, sizeof(*e));
  const char *name = path;
  if (strncmp(path, "mass:/DVD/", 10) == 0) {
    snprintf(e->tag, sizeof(e->tag), "DVD");
    e->tag_col = GFX_COL_ACCENT_DEEP;
    e->tag_fg = GFX_COL_TEXT;
    name = path + 10;
  } else if (strncmp(path, "mass:/CD/", 9) == 0) {
    snprintf(e->tag, sizeof(e->tag), "CD");
    e->tag_col = GFX_COL_PS_SQUARE;
    e->tag_fg = GFX_COL_TEXT;
    name = path + 9;
  } else if (strncmp(path, "mass:/", 6) == 0) {
    snprintf(e->tag, sizeof(e->tag), "USB");
    e->tag_col = GFX_RGBA(36, 98, 178, 118);
    e->tag_fg = GFX_COL_ACCENT;
    name = path + 6;
  } else {
    snprintf(e->tag, sizeof(e->tag), "ISO");
    e->tag_col = GFX_RGBA(36, 98, 178, 118);
    e->tag_fg = GFX_COL_ACCENT;
  }
  ui_short_path(name, e->label, sizeof(e->label));
}

/* Fill a UI plan card struct from an install_plan_t. */
static void fill_plan_card(const char *iso_path, const install_plan_t *plan,
                           ui_plan_card_t *c) {
  memset(c, 0, sizeof(*c));
  c->valid = plan->valid;
  ui_short_path(iso_path, c->file_short, sizeof(c->file_short));
  if (!plan->valid)
    return;

  snprintf(c->title, sizeof(c->title), "%.32s",
           plan->volume_id[0] ? plan->volume_id : "(untitled)");
  snprintf(c->partition, sizeof(c->partition), "%.32s", plan->partition_name);

  if (plan->disc_type == 0x12)
    snprintf(c->media, sizeof(c->media), "CD");
  else if (plan->layer1_start > 0)
    snprintf(c->media, sizeof(c->media), "DVD9");
  else
    snprintf(c->media, sizeof(c->media), "DVD");

  char size_buf[20];
  ui_fmt_size(plan->iso_size_mb, size_buf, sizeof(size_buf));
  snprintf(c->size_str, sizeof(c->size_str), "%.19s", size_buf);

  char buckets[36];
  size_t off =
      (size_t)snprintf(buckets, sizeof(buckets), "%.4s",
                       plan->main_size_str ? plan->main_size_str : "");
  int i;
  for (i = 0; i < plan->subs_needed && off + 6 < sizeof(buckets); i++) {
    off += (size_t)snprintf(buckets + off, sizeof(buckets) - off, "+%.4s",
                            plan->sub_size_strs[i] ? plan->sub_size_strs[i]
                                                   : "");
  }
  if (plan->subs_needed > 0) {
    char tot_sz[20];
    ui_fmt_size(plan->main_part_size_mb + plan->subs_total_size_mb, tot_sz,
                sizeof(tot_sz));
    snprintf(c->layout_str, sizeof(c->layout_str), "%.19s -> %.35s (%.19s)",
             size_buf, buckets, tot_sz);
  } else {
    snprintf(c->layout_str, sizeof(c->layout_str), "%.19s -> %.35s", size_buf,
             buckets);
  }

  c->warning_dvd9 = (plan->iso_size_mb > 4500 && plan->layer1_start == 0);
}

/* Run the create + format + stream sequence for one planned ISO.
 * Returns STREAM_OK on success, STREAM_CANCELLED if the copy was
 * cancelled with Triangle, or STREAM_ERROR on any failure. Any
 * failure or cancellation after the partition exists removes the
 * partial installation so the HDD never keeps a broken game. */
static int install_one(const install_plan_t *plan, const char *iso_path,
                       const char *section) {
  if (!plan->valid)
    return STREAM_ERROR;

  int exists = partition_exists(plan->partition_name);
  if (exists < 0)
    return STREAM_ERROR;
  if (exists == 2)
    return STREAM_ERROR; /* refuse to overwrite non-HDL partition */
  if (exists == 1) {
    int rret = partition_remove(plan->partition_name);
    if (rret < 0)
      return STREAM_ERROR;
  }

  if (execute_install(plan, section) < 0)
    return STREAM_ERROR;

  int sret = stream_iso_to_partition(plan, iso_path);
  if (sret != STREAM_OK)
    (void)partition_remove(plan->partition_name);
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

  DIR *d = NULL;
  int tries;
  for (tries = 0; tries < 30; tries++) {
    int pct = ((tries + 1) * 100) / 30;
    ui_usb_scan_render(badge, pct);
    d = opendir("mass:/");
    if (d)
      break;
    delay_ms(100);
  }
  if (!d) {
    ui_show_message("Install from USB", badge, "No USB Drive Detected",
                    "NOT FOUND", UI_TONE_ERR, GFX_ICON_USB,
                    "USB Device Unavailable",
                    "No USB mass-storage drive responded after 3 seconds.",
                    "Insert a FAT32 or exFAT USB stick and try again.", NULL);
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
    char detail[96];
    snprintf(detail, sizeof(detail),
             "No .iso or .iso.001 files found (%d entries scanned).", total);
    ui_show_message("Install from USB", badge, "No ISO Images Found", "EMPTY",
                    UI_TONE_WARN, GFX_ICON_DISC, "Nothing to Install", detail,
                    "Place PS2 ISOs inside /, /DVD/, or /CD/ on your USB.",
                    NULL);
    return;
  }

  static ui_pick_entry_t entries[MAX_ISOS];
  int i;
  for (i = 0; i < iso_count; i++)
    fill_iso_entry(isos[i], &entries[i]);

  static int selected[MAX_ISOS];
  int n_selected = pick_items("Install from USB", badge, "Select ISO Images",
                              "GAME IMAGE", "SOURCE", entries, iso_count,
                              selected, 1);
  if (n_selected == 0) {
    ui_show_message("Install from USB", badge, "Cancelled", NULL,
                    UI_TONE_MUTED, GFX_ICON_WARN, "Selection Cancelled",
                    "No games were selected for installation.",
                    "Nothing was written or deleted.", NULL);
    return;
  }

  uint32_t hdd_max_part_mb = hdd_get_max_partition_size_mb();
  if (hdd_max_part_mb == 0) {
    ui_show_message("Install Error", badge, "HDD Unavailable", "ERROR",
                    UI_TONE_ERR, GFX_ICON_HDD, "Cannot Access Internal HDD",
                    "HDD was not detected or is not APA-formatted.",
                    "Check your Network Adapter / HDD and try again.", NULL);
    return;
  }

  static install_plan_t plans[MAX_ISOS];
  static ui_plan_card_t plan_cards[MAX_ISOS];
  int card_count = 0;
  int invalid = 0;
  int compact = (n_selected > 2);

  for (i = 0; i < iso_count; i++) {
    if (!selected[i])
      continue;
    int ok = (compute_install_plan(isos[i], &plans[i], hdd_max_part_mb) == 0 &&
              plans[i].valid);
    if (!ok) {
      plans[i].valid = 0;
      invalid++;
    }
    fill_plan_card(isos[i], &plans[i], &plan_cards[card_count++]);
  }

  char note_line[96] = "";
  if (compact && card_count > 8) {
    snprintf(note_line, sizeof(note_line), "+ %d more selected game(s) queued",
             card_count - 8);
  } else if (iso_truncated) {
    snprintf(note_line, sizeof(note_line),
             "Note: USB picker shows the first %d ISOs (limit reached).",
             MAX_ISOS);
  }

  ui_plan_render(badge, "Checking Selected ISO Images...", "VALIDATING",
                 UI_TONE_ACCENT, plan_cards, card_count, compact, note_line,
                 iso_truncated ? UI_TONE_WARN : UI_TONE_MUTED,
                 "Please wait - reading ISO9660 headers and SYSTEM.CNF...");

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
    char emsg[96];
    if (invalid > 0 && duplicate > 0)
      snprintf(emsg, sizeof(emsg),
               "%d invalid ISO(s) and %d duplicate ID(s). Nothing written.",
               invalid, duplicate);
    else if (duplicate > 0)
      snprintf(emsg, sizeof(emsg),
               "%d duplicate partition ID(s) detected. Nothing written.",
               duplicate);
    else
      snprintf(emsg, sizeof(emsg),
               "%d invalid ISO(s) detected. Nothing was written or deleted.",
               invalid);
    ui_plan_render(badge, "Install Plan Failed", "ABORTED", UI_TONE_ERR,
                   plan_cards, card_count, compact, emsg, UI_TONE_ERR, NULL);
    return;
  }

  /* Ask before replacing any existing HDL partition; refuse non-HDL. */
  uint64_t reclaim_mb = 0;
  for (i = 0; i < iso_count; i++) {
    if (!selected[i])
      continue;
    int exists = partition_exists(plans[i].partition_name);
    if (exists < 0) {
      ui_show_message("Install Error", badge, "Cannot Read HDD", "ERROR",
                      UI_TONE_ERR, GFX_ICON_HDD, "HDD Enumeration Failed",
                      "Could not read the hdd0: partition list.",
                      "Nothing was written or deleted.", NULL);
      return;
    }
    if (exists == 2) {
      char line1[96];
      snprintf(line1, sizeof(line1), "%.40s is NOT an HDL game.",
               plans[i].partition_name);
      ui_show_message(
          "Safety Abort", badge, "Partition Name Collision", "REFUSED",
          UI_TONE_ERR, GFX_ICON_WARN, "Protected Partition Detected", line1,
          "Refusing to overwrite. Nothing was written or deleted.", NULL);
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
    ui_show_message("Install from USB", badge, "Nothing to Install", NULL,
                    UI_TONE_OK, GFX_ICON_CHECK, "Existing Games Kept",
                    "All conflicting games were left untouched.",
                    "Nothing was written or deleted.", NULL);
    return;
  }

  /* Verify free space (including confirmed replacements) before writing. */
  uint32_t free_mb = 0;
  if (hdd_get_free_mb(&free_mb, NULL) < 0) {
    ui_show_message("Install Error", badge, "HDD Unavailable", "ERROR",
                    UI_TONE_ERR, GFX_ICON_HDD, "Cannot Access Internal HDD",
                    "HDD was not detected or is not APA-formatted.",
                    "Nothing was written or deleted.", NULL);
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
      snprintf(line1, sizeof(line1), "Need %s  |  Free %s (+ %s reclaimed)",
               need_sz, free_sz, rec_sz);
    } else {
      snprintf(line1, sizeof(line1), "Need %s  |  Available %s", need_sz,
               free_sz);
    }
    ui_show_message("Not Enough Space", badge, "Insufficient HDD Space",
                    "ABORTED", UI_TONE_ERR, GFX_ICON_ERR,
                    "HDD Space Check Failed", line1,
                    "Free up space on the HDD and try again.", NULL);
    return;
  }

  char need_sz[24], free_sz[24];
  ui_fmt_size((uint32_t)need_mb, need_sz, sizeof(need_sz));
  ui_fmt_size(free_mb, free_sz, sizeof(free_sz));

  char q_line[80];
  snprintf(q_line, sizeof(q_line), "Games queued: %d game%s", n_selected,
           n_selected == 1 ? "" : "s");
  char n_line[96];
  snprintf(n_line, sizeof(n_line), "Space required: %s (%lu MB)", need_sz,
           (unsigned long)need_mb);
  char f_line[112];
  if (reclaim_mb > 0) {
    char rec_sz[24];
    ui_fmt_size((uint32_t)reclaim_mb, rec_sz, sizeof(rec_sz));
    snprintf(f_line, sizeof(f_line),
             "Space available: %s (+ %s from replaced)", free_sz, rec_sz);
  } else {
    snprintf(f_line, sizeof(f_line), "Space available: %s (%lu MB)", free_sz,
             (unsigned long)free_mb);
  }

  const char *confirm_lines[3] = {q_line, n_line, f_line};
  if (!ui_confirm_countdown(
          "Confirm Install", badge, "Ready to Install", "WET RUN", UI_TONE_WARN,
          confirm_lines, 3,
          "Confirmed replacements are removed before copying starts.", 10)) {
    ui_show_message("Confirm Install", badge, "Install Aborted", "CANCELLED",
                    UI_TONE_OK, GFX_ICON_CHECK, "Cancelled Safely",
                    "Cancelled before any HDD changes were made.",
                    "Nothing was written or deleted.", NULL);
    return;
  }

  int ok = 0, failed = 0, cancelled = 0;
  int batch_idx = 0;
  for (i = 0; i < iso_count; i++) {
    if (!selected[i])
      continue;
    batch_idx++;
    char hdr[48];
    snprintf(hdr, sizeof(hdr), "Installing (%d/%d)", batch_idx, n_selected);
    int iret = install_one(&plans[i], isos[i], hdr);
    if (iret == STREAM_OK) {
      ok++;
    } else if (iret == STREAM_CANCELLED) {
      cancelled = 1;
      break;
    } else {
      failed++;
    }
  }

  format_hdd_badge(badge, sizeof(badge));
  ui_tone_t sum_tone = UI_TONE_OK;
  gfx_icon_t sum_icon = GFX_ICON_CHECK;
  const char *sum_title = "All Games Installed";
  const char *sum_badge = "SUCCESS";
  if (cancelled) {
    sum_tone = UI_TONE_WARN;
    sum_icon = GFX_ICON_WARN;
    sum_title = "Installation Cancelled";
    sum_badge = "CANCELLED";
  } else if (failed > 0) {
    sum_tone = UI_TONE_WARN;
    sum_icon = GFX_ICON_WARN;
    sum_title = "Finished With Errors";
    sum_badge = "PARTIAL";
  }

  char line1[112];
  snprintf(line1, sizeof(line1), "Succeeded: %d     |     Failed: %d%s", ok,
           failed, cancelled ? "     |     Remaining skipped" : "");
  const char *line2 =
      cancelled ? "Partial game data was removed to keep your HDD clean."
      : failed > 0 ? "Check failed ISOs and free space before retrying."
                   : "Launch Open PS2 Loader (OPL) to play your new games.";
  ui_show_message("Install Summary", badge, sum_title, sum_badge, sum_tone,
                  sum_icon, "Batch Result", line1, line2, NULL);
}

/* Manage flow: list installed HDL partitions, batch-pick, delete
 * after a cancellable 10-second confirmation window. */
static void manage_hdl_partitions(void) {
  char badge[32];
  format_hdd_badge(badge, sizeof(badge));

  uint32_t free_mb = 0;
  if (hdd_get_free_mb(&free_mb, NULL) < 0) {
    ui_show_message("Manage Games", badge, "HDD Unavailable", "ERROR",
                    UI_TONE_ERR, GFX_ICON_HDD, "Cannot Access Internal HDD",
                    "HDD was not detected or is not APA-formatted.",
                    "Check your Network Adapter / HDD and try again.", NULL);
    return;
  }

  static char names[MAX_PARTS][33];
  static uint32_t sizes[MAX_PARTS];
  int truncated = 0;
  int n = list_hdl_partitions(names, sizes, MAX_PARTS, &truncated);
  if (n < 0) {
    ui_show_message("Manage Games", badge, "Cannot Read HDD", "ERROR",
                    UI_TONE_ERR, GFX_ICON_HDD, "HDD Enumeration Failed",
                    "Could not read the hdd0: partition list.",
                    "Nothing was deleted.", NULL);
    return;
  }
  if (n == 0) {
    ui_show_message("Manage Games", badge, "No HDL Games Installed", NULL,
                    UI_TONE_MUTED, GFX_ICON_DISC, "Library Is Empty",
                    "No HDLoader game partitions were found on HDD.",
                    "Install games from USB first to see them here.", NULL);
    return;
  }

  static ui_pick_entry_t entries[MAX_PARTS];
  int i;
  for (i = 0; i < n; i++) {
    memset(&entries[i], 0, sizeof(entries[i]));
    snprintf(entries[i].tag, sizeof(entries[i].tag), "HDL");
    entries[i].tag_col = GFX_RGBA(32, 76, 148, 118);
    entries[i].tag_fg = GFX_COL_ACCENT;
    snprintf(entries[i].label, sizeof(entries[i].label), "%.32s", names[i]);
    ui_fmt_size(sizes[i], entries[i].meta, sizeof(entries[i].meta));
  }

  static int selected[MAX_PARTS];
  int n_sel = pick_items("Manage Games", badge, "Select Games to Remove",
                         "HDL PARTITION", "SIZE", entries, n, selected, 0);
  if (n_sel == 0) {
    ui_show_message("Manage Games", badge, "Cancelled", NULL, UI_TONE_MUTED,
                    GFX_ICON_WARN, "No Changes Made",
                    "No installed games were selected for removal.",
                    "Your HDD library was left untouched.", NULL);
    return;
  }

  uint64_t reclaim_mb = 0;
  char preview[88];
  size_t poff = 0;
  preview[0] = '\0';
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
  char del_line1[96];
  snprintf(del_line1, sizeof(del_line1),
           "Deleting %d game%s  |  Reclaiming ~%s", n_sel,
           n_sel == 1 ? "" : "s", rec_sz);

  char note_line[80] = "This action cannot be undone.";
  if (truncated) {
    snprintf(note_line, sizeof(note_line),
             "Note: list showed first %d partitions. Cannot be undone.",
             MAX_PARTS);
  }

  const char *del_lines[2] = {del_line1, preview};
  if (!ui_confirm_countdown("Confirm Delete", badge, "Permanently Delete Games",
                            "DANGER", UI_TONE_ERR, del_lines, 2, note_line,
                            10)) {
    ui_show_message("Confirm Delete", badge, "Delete Aborted", "CANCELLED",
                    UI_TONE_OK, GFX_ICON_CHECK, "Cancelled Safely",
                    "Cancelled before any partitions were removed.",
                    "Nothing was deleted.", NULL);
    return;
  }

  static ui_del_row_t del_rows[MAX_PARTS];
  int row_count = 0;
  for (i = 0; i < n; i++) {
    if (!selected[i])
      continue;
    snprintf(del_rows[row_count].name, sizeof(del_rows[row_count].name),
             "%.32s", names[i]);
    snprintf(del_rows[row_count].status, sizeof(del_rows[row_count].status),
             "QUEUED");
    del_rows[row_count].tone = UI_TONE_MUTED;
    row_count++;
  }

  int ok = 0, failed = 0;
  uint64_t freed_mb = 0;
  int ridx = 0;
  for (i = 0; i < n; i++) {
    if (!selected[i])
      continue;
    snprintf(del_rows[ridx].status, sizeof(del_rows[ridx].status), "...");
    del_rows[ridx].tone = UI_TONE_WARN;
    ui_delete_render("Deleting Games", badge, "Removing Selected Partitions...",
                     "WORKING", UI_TONE_WARN, del_rows, row_count, NULL);

    int rret = partition_remove(names[i]);
    if (rret == 0) {
      ok++;
      freed_mb += (uint64_t)sizes[i];
      snprintf(del_rows[ridx].status, sizeof(del_rows[ridx].status), "REMOVED");
      del_rows[ridx].tone = UI_TONE_OK;
    } else {
      failed++;
      snprintf(del_rows[ridx].status, sizeof(del_rows[ridx].status),
               "FAIL %d", rret);
      del_rows[ridx].tone = UI_TONE_ERR;
    }
    ridx++;
  }

  format_hdd_badge(badge, sizeof(badge));
  char freed_sz[24];
  ui_fmt_size((uint32_t)freed_mb, freed_sz, sizeof(freed_sz));
  char summary[112];
  snprintf(summary, sizeof(summary),
           "Removed: %d   |   Failed: %d   |   Freed: ~%s", ok, failed,
           freed_sz);

  ui_delete_render("Delete Summary", badge,
                   failed == 0 ? "Delete Complete"
                               : "Delete Finished With Errors",
                   failed == 0 ? "DONE" : "PARTIAL",
                   failed == 0 ? UI_TONE_OK : UI_TONE_WARN, del_rows, row_count,
                   summary);
}

int main(int argc, char *argv[]) {
  (void)argc;
  (void)argv;

  ui_theme_init();

  if (boot_iop_with_modules() < 0) {
    SleepThread();
    return 1;
  }

  if (!pad_init()) {
    ui_hdd_info_t hdd;
    hdd_fill_ui_info(&hdd);
    ui_show_no_pad(&hdd);
    SleepThread();
    return 0;
  }

  int exit_now = 0;
  while (!exit_now) {
    char badge[32];
    ui_hdd_info_t hdd;
    format_hdd_badge(badge, sizeof(badge));
    hdd_fill_ui_info(&hdd);

    int mode = pick_mode(badge, &hdd);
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

    if (!exit_now)
      wait_for_any_button();
  }

  ui_show_exit();
  wait_for_any_button();
  return 0;
}
